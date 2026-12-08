# Maintainer: Adilet <deathnewacc@gmail.com>
pkgname=fswap
pkgver=1.1.0
pkgrel=1
pkgdesc="Fast atomic and content file/directory swapping utility for Linux"
arch=('x86_64' 'aarch64')
url="https://github.com/ReBuss666/fswap"
license=('MIT')
depends=('glibc' 'gcc-libs')
makedepends=('make' 'gcc')
optdepends=(
  'bash-completion: command auto-completion support for Bash'
  'zsh: command auto-completion support for Zsh'
)
source=("$pkgname-$pkgver.tar.gz::$url/archive/refs/tags/v$pkgver.tar.gz")
sha256sums=('SKIP')

build() {
  cd "$pkgname-$pkgver"
  make
}

check() {
  cd "$pkgname-$pkgver"
  make test
}

package() {
  cd "$pkgname-$pkgver"
  make PREFIX=/usr DESTDIR="$pkgdir" install
  install -Dm644 LICENSE "$pkgdir/usr/share/licenses/$pkgname/LICENSE"
}
