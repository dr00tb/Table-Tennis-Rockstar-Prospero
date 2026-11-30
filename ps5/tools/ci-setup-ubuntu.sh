#!/usr/bin/env bash
# Install what ps5/build.sh needs on Ubuntu 24.04, as found in the GitHub
# Actions runner image. Used by .github/workflows/ps5-release.yml; also a
# reference for building on Ubuntu by hand.
#
#   ps5/tools/ci-setup-ubuntu.sh
#
# Needs passwordless sudo. Puts unversioned clang/llvm tools and current meson
# and ninja on PATH through /usr/local/bin. The compiler is LLVM 23 from
# apt.llvm.org, the version the released builds are tested with on a console;
# LLVM_VERSION=19 uses Ubuntu's own packages instead.
set -euo pipefail

llvm=${LLVM_VERSION:-23}
export DEBIAN_FRONTEND=noninteractive

# Ubuntu's own archive servers have been unreachable for hours at a time, and
# apt then waits on them without end: use a mirror when they do not answer
# (UBUNTU_MIRROR picks one), and never wait long on any server.
echo 'Acquire::http::Timeout "30"; Acquire::https::Timeout "30"; Acquire::Retries "3";' \
    | sudo tee /etc/apt/apt.conf.d/80tt-timeouts >/dev/null
sudo apt-get install -y -qq --no-install-recommends ca-certificates curl >/dev/null 2>&1 || true
if [[ -n ${UBUNTU_MIRROR:-} ]] || ! curl -fsS -m 10 -o /dev/null http://archive.ubuntu.com/ubuntu/dists/noble/InRelease; then
    mirror=${UBUNTU_MIRROR:-https://mirrors.edge.kernel.org/ubuntu}
    echo "Using the Ubuntu mirror $mirror"
    sudo sed -i -E "s#https?://(archive|security)\.ubuntu\.com/ubuntu/?#$mirror/#g" \
        /etc/apt/sources.list.d/ubuntu.sources
fi
sudo apt-get update -qq
sudo apt-get install -y -qq --no-install-recommends ca-certificates curl gnupg
if ! apt-cache show "clang-$llvm" >/dev/null 2>&1; then
    curl -fsSL https://apt.llvm.org/llvm-snapshot.gpg.key | sudo gpg --dearmor --yes -o /usr/share/keyrings/apt-llvm-org.gpg
    codename=$(. /etc/os-release && echo "$VERSION_CODENAME")
    echo "deb [signed-by=/usr/share/keyrings/apt-llvm-org.gpg] https://apt.llvm.org/$codename/ llvm-toolchain-$codename-$llvm main" \
        | sudo tee /etc/apt/sources.list.d/apt-llvm-org.list >/dev/null
    sudo apt-get update -qq
fi
sudo apt-get install -y -qq --no-install-recommends \
    ca-certificates curl wget gh git xz-utils tar rsync zip unzip make pkg-config \
    gcc g++ libstdc++-14-dev cmake bison flex glslang-tools \
    python3 python3-pip python3-venv python3-mako python3-yaml python3-ply python3-packaging \
    "clang-$llvm" "lld-$llvm" "llvm-$llvm" "llvm-$llvm-dev" "libclang-rt-$llvm-dev" \
    libgtk-3-dev libx11-xcb-dev libxcb1-dev libsdl2-dev liblz4-dev libvulkan-dev

for tool in clang clang++ lld ld.lld llvm-ar llvm-ranlib llvm-nm llvm-objcopy llvm-readelf \
            llvm-strip llvm-config; do
    [[ -x /usr/bin/$tool-$llvm ]] && sudo ln -sf "/usr/bin/$tool-$llvm" "/usr/local/bin/$tool"
done

# The distribution's meson is older than the graphics driver's build wants.
sudo python3 -m venv /opt/buildtools
sudo /opt/buildtools/bin/pip install -q meson ninja mako pyyaml ply packaging
sudo ln -sf /opt/buildtools/bin/meson /opt/buildtools/bin/ninja /usr/local/bin/

clang --version | head -1
cmake --version | head -1
meson --version
ninja --version
