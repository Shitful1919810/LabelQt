#!/usr/bin/env bash
# Run in a disposable distribution container. Install only when explicitly requested.
set -euo pipefail
generator=${1:?expected RPM or DEB}
case "$generator" in
  RPM) ext=rpm ;;
  DEB) ext=deb ;;
  *) exit 2 ;;
esac
export QT_QPA_PLATFORM=offscreen
build=build/linux/release
out="$PWD/build/release/$generator"
mkdir -p "$out"
cmake --preset linux-release -DLABELQT_RPM_DIST_TAG=fc45 -DLABELQT_INSTALL_OFFICIAL_AUTOMATION_SCRIPTS=OFF -DCMAKE_REQUIRE_FIND_PACKAGE_LibArchive=ON
cmake --build --preset linux-release --parallel "${CMAKE_BUILD_PARALLEL_LEVEL:-3}"
ctest --test-dir "$build" --output-on-failure --timeout 180
cpack --config "$build/CPackConfig.cmake" -G "$generator" -B "$out"
cd "$out"
packages=(*."$ext")
if [[ ${#packages[@]} != 1 || ! -f ${packages[0]} ]]; then
  echo "Expected exactly one $generator package in $out" >&2
  exit 1
fi
package=${packages[0]}
sha256sum -c "$package.sha256"
[[ ${2:-} == --install-test ]] || exit 0
if [[ $ext == rpm ]]; then
  rpm -K --nosignature "$package"
  dnf --setopt=tsflags= install -y "./$package"
else
  dpkg-deb --info "$package"
  # Minimal Ubuntu images exclude /usr/share/doc by default.
  dpkg --path-include="/usr/share/doc/labelqt/*" -i "./$package"
fi
labelqt --version | grep -Fx "LabelQt ${VERSION:?}"
for notice in NOTICE.txt GPL-3.0-only.txt LGPL-3.0-only.txt; do
  test -s "/usr/share/doc/labelqt/licenses/Qt/$notice"
done
if [[ $ext == rpm ]]; then rpm -e labelqt; else dpkg -r labelqt; fi
