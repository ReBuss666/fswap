#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <system_error>
#include <unistd.h>
#include <vector>

namespace fs = std::filesystem;

#ifndef FSWAP_VERSION
#define FSWAP_VERSION "1.1.0"
#endif

#ifndef RENAME_EXCHANGE
#define RENAME_EXCHANGE (1 << 1)
#endif

namespace {

int sys_renameat2(int olddirfd, const char *oldpath, int newdirfd,
                  const char *newpath, unsigned int flags) {
  return static_cast<int>(
      syscall(SYS_renameat2, olddirfd, oldpath, newdirfd, newpath, flags));
}

fs::path get_state_file_path() {
  if (const char *xdg = std::getenv("XDG_STATE_HOME"); xdg && *xdg != '\0') {
    return fs::path(xdg) / "fswap" / "last_swap";
  }
  if (const char *home = std::getenv("HOME"); home && *home != '\0') {
    return fs::path(home) / ".local" / "state" / "fswap" / "last_swap";
  }
  return fs::path("/var/tmp") / ("fswap_state_" + std::to_string(getuid()));
}

struct Options {
  bool atomic = false;     // -a
  bool swap_perms = false; // -p
  bool undo = false;       // -u
  bool dry_run = false;    // -n
  bool verbose = false;    // -v
  bool version = false;    // -V
  bool help = false;       // -h
  std::vector<fs::path> files;
};

void print_help(const char *prog_name) {
  std::cout
      << "Usage: " << prog_name << " [FLAGS] <path1> <path2>\n"
      << "       " << prog_name << " -u [-v] [-n]\n\n"
      << "Swaps two files or two directories (both must be of the same type).\n"
      << "By default, only contents are swapped. Permissions and inodes of the\n"
      << "files/directories themselves remain unchanged.\n\n"
      << "For directories, the entire contents are swapped recursively.\n\n"
      << "Flags:\n"
      << "  -a, --atomic    Swap entries atomically using RENAME_EXCHANGE\n"
      << "                  (permissions, ownership, and inodes move together).\n"
      << "                  Falls back to content + permission swap if across\n"
      << "                  devices or unsupported by the filesystem.\n"
      << "  -p, --perms     Swap permissions as well (used in default content "
         "mode).\n"
      << "  -u, --undo      Undo the last swap operation.\n"
      << "  -n, --dry-run   Show what would be done without making changes.\n"
      << "  -v, --verbose   Show detailed output.\n"
      << "  -V, --version   Show version information.\n"
      << "  -h, --help      Show this help message.\n\n"
      << "Examples:\n"
      << "  " << prog_name << " conf conf.bak             # swap two files\n"
      << "  " << prog_name
      << " dir1 dir2                 # swap two directories\n"
      << "  " << prog_name << " -a file1 file2            # atomic swap\n"
      << "  " << prog_name
      << " -p script.sh script.old   # swap content & permissions\n"
      << "  " << prog_name << " -n -a dir1 dir2           # preview swap\n"
      << "  " << prog_name << " -u                        # undo last swap\n";
}

bool parse_arguments(int argc, char *argv[], Options &opts) {
  bool no_more_flags = false;
  for (int i = 1; i < argc; ++i) {
    std::string arg = argv[i];

    if (!no_more_flags && arg == "--") {
      no_more_flags = true;
    } else if (!no_more_flags && arg.length() > 1 && arg[0] == '-') {
      if (arg == "--atomic")
        opts.atomic = true;
      else if (arg == "--perms")
        opts.swap_perms = true;
      else if (arg == "--undo")
        opts.undo = true;
      else if (arg == "--dry-run")
        opts.dry_run = true;
      else if (arg == "--verbose")
        opts.verbose = true;
      else if (arg == "--version")
        opts.version = true;
      else if (arg == "--help")
        opts.help = true;
      else if (arg[1] != '-') {
        for (size_t j = 1; j < arg.length(); ++j) {
          switch (arg[j]) {
          case 'a':
            opts.atomic = true;
            break;
          case 'p':
            opts.swap_perms = true;
            break;
          case 'u':
            opts.undo = true;
            break;
          case 'n':
            opts.dry_run = true;
            break;
          case 'v':
            opts.verbose = true;
            break;
          case 'V':
            opts.version = true;
            break;
          case 'h':
            opts.help = true;
            break;
          default:
            std::cerr << "Error: Unknown flag: -" << arg[j] << "\n"
                      << "Try '" << argv[0] << " -h' for help.\n";
            return false;
          }
        }
      } else {
        std::cerr << "Error: Unknown flag: " << arg << "\n"
                  << "Try '" << argv[0] << " -h' for help.\n";
        return false;
      }
    } else {
      opts.files.emplace_back(arg);
    }
  }
  return true;
}

void save_state(const Options &opts, const fs::path &f1, const fs::path &f2) {
  fs::path state_file = get_state_file_path();
  std::error_code ec;
  if (state_file.has_parent_path()) {
    fs::create_directories(state_file.parent_path(), ec);
  }

  int fd = ::open(state_file.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_NOFOLLOW,
                  0600);
  if (fd < 0) {
    if (opts.verbose) {
      std::cerr << "[Warning] Could not save undo state to " << state_file
                << ": " << std::strerror(errno) << "\n";
    }
    return;
  }

  std::string mode =
      opts.atomic ? "atomic" : (opts.swap_perms ? "perms" : "content");
  std::string data = mode + "\n" + fs::absolute(f1).lexically_normal().string() +
                     "\n" + fs::absolute(f2).lexically_normal().string() + "\n";

  const char *ptr = data.data();
  size_t remaining = data.size();
  while (remaining > 0) {
    ssize_t written = ::write(fd, ptr, remaining);
    if (written < 0) {
      if (errno == EINTR)
        continue;
      break;
    }
    ptr += written;
    remaining -= static_cast<size_t>(written);
  }
  ::close(fd);
}

bool load_state(Options &opts) {
  fs::path state_file = get_state_file_path();
  std::ifstream in(state_file);
  if (!in)
    return false;

  std::string mode, p1, p2;
  if (std::getline(in, mode) && std::getline(in, p1) && std::getline(in, p2) &&
      !p1.empty() && !p2.empty()) {
    opts.atomic = (mode == "atomic");
    opts.swap_perms = (mode == "perms");
    opts.files = {fs::path(p1), fs::path(p2)};
    return true;
  }
  return false;
}

fs::path make_temp_file(const fs::path &near_path) {
  std::error_code ec;
  fs::path real_path = fs::weakly_canonical(near_path, ec);
  fs::path parent =
      (!ec && real_path.has_parent_path()) ? real_path.parent_path() : ".";

  auto try_create = [](const fs::path &dir) -> fs::path {
    std::string tmpl = (dir / ".fswap.XXXXXX").string();
    std::vector<char> buf(tmpl.begin(), tmpl.end());
    buf.push_back('\0');
    int fd = ::mkstemp(buf.data());
    if (fd < 0)
      return {};
    ::close(fd);
    return fs::path(buf.data());
  };

  fs::path tmp = try_create(parent);
  if (!tmp.empty())
    return tmp;

  tmp = try_create(fs::temp_directory_path(ec));
  if (!tmp.empty())
    return tmp;

  throw std::runtime_error("Failed to create temporary file: " +
                           std::string(std::strerror(errno)));
}

fs::path make_temp_dir(const fs::path &near_path) {
  std::error_code ec;
  fs::path real_path = fs::weakly_canonical(near_path, ec);
  fs::path parent =
      (!ec && real_path.has_parent_path()) ? real_path.parent_path() : ".";

  auto try_create = [](const fs::path &dir) -> fs::path {
    std::string tmpl = (dir / ".fswap.XXXXXX").string();
    std::vector<char> buf(tmpl.begin(), tmpl.end());
    buf.push_back('\0');
    char *res = ::mkdtemp(buf.data());
    if (!res)
      return {};
    return fs::path(res);
  };

  fs::path tmp = try_create(parent);
  if (!tmp.empty())
    return tmp;

  tmp = try_create(fs::temp_directory_path(ec));
  if (!tmp.empty())
    return tmp;

  throw std::runtime_error("Failed to create temporary directory: " +
                           std::string(std::strerror(errno)));
}

bool copy_content(const fs::path &src, const fs::path &dst) {
  std::ifstream in(src, std::ios::binary);
  if (!in)
    return false;

  std::ofstream out(dst, std::ios::binary | std::ios::trunc);
  if (!out)
    return false;

  std::error_code ec;
  auto fsize = fs::file_size(src, ec);
  constexpr size_t MIN_BUF = 64 * 1024;
  constexpr size_t MAX_BUF = 4 * 1024 * 1024;
  size_t buf_size =
      ec ? MAX_BUF
         : std::clamp<size_t>(static_cast<size_t>(fsize), MIN_BUF, MAX_BUF);

  std::vector<char> buffer(buf_size);

  while (in) {
    in.read(buffer.data(), static_cast<std::streamsize>(buffer.size()));
    std::streamsize count = in.gcount();
    if (count > 0) {
      out.write(buffer.data(), count);
      if (!out)
        return false;
    }
  }

  if (in.bad())
    return false;

  out.flush();
  return out.good();
}

void swap_file_contents(const fs::path &f1, const fs::path &f2) {
  fs::path temp = make_temp_file(f1);

  if (!copy_content(f1, temp)) {
    std::error_code ec;
    fs::remove(temp, ec);
    throw std::runtime_error("Failed to back up " + f1.string());
  }

  if (!copy_content(f2, f1)) {
    if (copy_content(temp, f1)) {
      std::error_code ec;
      fs::remove(temp, ec);
      throw std::runtime_error("Failed to write to " + f1.string() +
                               " (original content restored)");
    }
    throw std::runtime_error("Failed to write to " + f1.string() +
                             ". Backup of " + f1.string() +
                             " kept at: " + temp.string());
  }

  if (!copy_content(temp, f2)) {
    throw std::runtime_error("Failed to write to " + f2.string() +
                             ". Backup of " + f1.string() +
                             " kept at: " + temp.string());
  }

  std::error_code ec;
  fs::remove(temp, ec);
}

bool same_device(const fs::path &a, const fs::path &b) {
  struct stat sa {};
  struct stat sb {};
  if (::stat(a.c_str(), &sa) != 0 || ::stat(b.c_str(), &sb) != 0)
    return false;
  return sa.st_dev == sb.st_dev;
}

void move_dir_entries(const fs::path &src, const fs::path &dst) {
  std::vector<fs::path> entries;
  for (const auto &entry : fs::directory_iterator(src)) {
    entries.push_back(entry.path().filename());
  }
  for (const auto &name : entries) {
    fs::rename(src / name, dst / name);
  }
}

void clear_dir(const fs::path &dir) {
  for (const auto &entry : fs::directory_iterator(dir)) {
    fs::remove_all(entry.path());
  }
}

void copy_dir_into(const fs::path &src, const fs::path &dst) {
  fs::copy(src, dst,
           fs::copy_options::recursive | fs::copy_options::copy_symlinks |
               fs::copy_options::overwrite_existing);
}

void swap_dir_contents(const fs::path &d1, const fs::path &d2, bool verbose) {
  fs::path temp = make_temp_dir(d1);

  if (same_device(d1, d2) && same_device(d1, temp)) {
    if (verbose)
      std::cout << "[Info] Using fast same-filesystem directory entry swap...\n";
    try {
      move_dir_entries(d1, temp);
      move_dir_entries(d2, d1);
      move_dir_entries(temp, d2);
    } catch (...) {
      std::cerr << "Operation failed midway. Moved entries from " << d1
                << " may remain in: " << temp << "\n";
      throw;
    }
    std::error_code ec;
    fs::remove(temp, ec);
    return;
  }

  if (verbose)
    std::cout << "[Info] Cross-device directories; copying recursively...\n";

  try {
    copy_dir_into(d1, temp);
  } catch (...) {
    std::error_code ec;
    fs::remove_all(temp, ec);
    throw;
  }

  try {
    clear_dir(d1);
    copy_dir_into(d2, d1);
    clear_dir(d2);
    copy_dir_into(temp, d2);
  } catch (...) {
    std::cerr << "Operation failed midway. Backup of " << d1
              << " kept at: " << temp << "\n";
    throw;
  }
  fs::remove_all(temp);
}

// Strip trailing slash: "dir/" -> "dir"
fs::path normalize(const fs::path &p) {
  fs::path n = p.lexically_normal();
  if (!n.has_filename() && n.has_parent_path())
    n = n.parent_path();
  return n;
}

bool is_inside(const fs::path &child, const fs::path &parent) {
  std::error_code ec1, ec2;
  fs::path c = fs::weakly_canonical(child, ec1);
  fs::path p = fs::weakly_canonical(parent, ec2);
  if (ec1 || ec2)
    return false;
  auto [pe, ce] = std::mismatch(p.begin(), p.end(), c.begin(), c.end());
  return pe == p.end();
}

bool is_supported(const fs::path &p) {
  std::error_code ec;
  auto st = fs::status(p, ec);
  if (ec)
    return false;
  return fs::is_regular_file(st) || fs::is_directory(st);
}

bool check_rw_access(const fs::path &p, bool is_dir) {
  int mode = R_OK | W_OK | (is_dir ? X_OK : 0);
  return ::access(p.c_str(), mode) == 0;
}

} // namespace

int main(int argc, char *argv[]) {
  Options opts;
  if (!parse_arguments(argc, argv, opts)) {
    return 1;
  }

  if (opts.version) {
    std::cout << "fswap " << FSWAP_VERSION << "\n";
    return 0;
  }

  if (opts.help) {
    print_help(argv[0]);
    return 0;
  }

  if (opts.undo) {
    if (!opts.files.empty()) {
      std::cerr << "Error: --undo does not accept path arguments.\n";
      return 1;
    }
    if (!load_state(opts)) {
      std::cerr << "Error: No previous swap to undo.\n";
      return 1;
    }
    if (opts.verbose) {
      std::cout << "[Info] Undoing last swap: " << opts.files[0] << " <-> "
                << opts.files[1] << "\n";
    }
  } else if (opts.files.size() != 2) {
    std::cerr << "Error: You must specify exactly two paths.\n"
              << "Try '" << argv[0] << " -h' for help.\n";
    return 1;
  }

  fs::path file1 = normalize(opts.files[0]);
  fs::path file2 = normalize(opts.files[1]);

  std::error_code ec1, ec2;
  auto sym1 = fs::symlink_status(file1, ec1);
  auto sym2 = fs::symlink_status(file2, ec2);
  bool both_symlinks =
      !ec1 && !ec2 && fs::is_symlink(sym1) && fs::is_symlink(sym2);

  bool is_dir1 = false;
  bool is_dir2 = false;

  if (!(opts.atomic && both_symlinks)) {
    for (const auto &p : {file1, file2}) {
      if (!is_supported(p)) {
        std::cerr << "Error: " << p
                  << " does not exist or is not a regular file/directory.\n";
        return 1;
      }
    }

    is_dir1 = fs::is_directory(file1);
    is_dir2 = fs::is_directory(file2);
    if (is_dir1 != is_dir2) {
      std::cerr << "Error: Cannot swap a file with a directory.\n";
      return 1;
    }

    std::error_code eq_ec;
    if (fs::equivalent(file1, file2, eq_ec)) {
      std::cerr << "Error: Both paths refer to the same object.\n";
      return 1;
    }

    if (is_dir1 && (is_inside(file1, file2) || is_inside(file2, file1))) {
      std::cerr << "Error: One directory is inside the other.\n";
      return 1;
    }
  } else {
    if (fs::weakly_canonical(file1) == fs::weakly_canonical(file2) &&
        fs::absolute(file1).lexically_normal() ==
            fs::absolute(file2).lexically_normal()) {
      std::cerr << "Error: Both paths refer to the same symlink.\n";
      return 1;
    }
  }

  if (opts.dry_run) {
    std::string action = opts.undo ? "Would undo swap" : "Would swap";
    if (opts.atomic) {
      std::cout << "[Dry-run] " << action << " atomically (RENAME_EXCHANGE): "
                << file1 << " <-> " << file2 << "\n";
    } else {
      std::cout << "[Dry-run] " << action << " contents"
                << (opts.swap_perms ? " and permissions" : "") << ": " << file1
                << " <-> " << file2 << "\n";
    }
    return 0;
  }

  try {
    if (opts.atomic) {
      if (opts.verbose) {
        std::cout << "[Info] Executing atomic swap: " << file1 << " <-> "
                  << file2 << "\n";
      }

      if (sys_renameat2(AT_FDCWD, file1.c_str(), AT_FDCWD, file2.c_str(),
                        RENAME_EXCHANGE) == 0) {
        if (opts.verbose)
          std::cout << "[OK] Atomic swap successful.\n";
      } else {
        int err = errno;
        if ((err == EXDEV || err == ENOSYS || err == EOPNOTSUPP) &&
            !both_symlinks) {
          if (opts.verbose) {
            std::cout << "[Warning] Atomic swap unavailable ("
                      << std::strerror(err)
                      << "). Falling back to content + permission swap.\n";
          }
          opts.atomic = false;
          opts.swap_perms = true;
        } else {
          std::cerr << "Error: renameat2 failed: " << std::strerror(err)
                    << "\n";
          return 1;
        }
      }
    }

    if (!opts.atomic) {
      if (!check_rw_access(file1, is_dir1)) {
        std::cerr << "Error: Insufficient permissions for " << file1 << ": "
                  << std::strerror(errno) << "\n";
        return 1;
      }
      if (!check_rw_access(file2, is_dir2)) {
        std::cerr << "Error: Insufficient permissions for " << file2 << ": "
                  << std::strerror(errno) << "\n";
        return 1;
      }

      if (opts.verbose) {
        std::cout << "[Info] Swapping contents: " << file1 << " <-> " << file2
                  << "\n";
      }

      if (is_dir1) {
        swap_dir_contents(file1, file2, opts.verbose);
      } else {
        swap_file_contents(file1, file2);
      }

      if (opts.swap_perms) {
        if (opts.verbose)
          std::cout << "[Info] Swapping permissions...\n";
        auto perms1 = fs::status(file1).permissions();
        auto perms2 = fs::status(file2).permissions();
        fs::permissions(file1, perms2, fs::perm_options::replace);
        fs::permissions(file2, perms1, fs::perm_options::replace);
      }

      if (opts.verbose)
        std::cout << "[OK] Content swap successful.\n";
    }

    if (!opts.undo) {
      save_state(opts, file1, file2);
    } else {
      std::error_code rm_ec;
      fs::remove(get_state_file_path(), rm_ec);
      if (opts.verbose)
        std::cout << "[OK] Undo completed. State cleared.\n";
    }

  } catch (const std::exception &e) {
    std::cerr << "Error: " << e.what() << "\n";
    return 1;
  }

  return 0;
}
