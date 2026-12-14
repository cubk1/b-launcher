#!/bin/sh
set -eu
out=$(realpath -m "$1")
arch=${2:-amd64}
case "$arch" in
    x86_64|amd64) deb_arch=amd64 ;;
    aarch64|arm64) deb_arch=arm64 ;;
    riscv64) deb_arch=riscv64 ;;
    loongarch64|loong64) deb_arch=loong64 ;;
    *) echo "Unsupported Linux sysroot arch: $arch" >&2; exit 1 ;;
esac

work=$(mktemp -d)
mkdir -p "$out"
cd "$work"

selinux_dev=libselinux1-dev
if [ "$deb_arch" = "loong64" ]; then
    selinux_dev=libselinux-dev
fi

set -- \
    libx11-dev libx11-6 libxext-dev libxext6 x11proto-dev libxrandr-dev libxrandr2 libxcursor-dev libxcursor1 \
    libxi-dev libxi6 libxfixes-dev libxfixes3 libxss-dev libxss1 libxrender-dev libxrender1 libxtst-dev libxtst6 \
    libxcb1-dev libxcb1 libxau-dev libxau6 libxdmcp-dev libxdmcp6 libbsd0 libmd0 \
    libwayland-dev libwayland-client0 libwayland-cursor0 libwayland-egl1 libwayland-server0 \
    libxkbcommon-dev libxkbcommon0 libdecor-0-dev libdecor-0-0 libffi-dev libffi8 \
    libegl-dev libegl1 libgl-dev libgl1 libglx-dev libglx0 libopengl0 libglvnd0 \
    libfontconfig-dev libfontconfig1 libdbus-1-dev libdbus-1-3 libudev-dev libudev1 \
    libpulse-dev libpulse0 libasound2-dev libasound2t64 libpipewire-0.3-dev libpipewire-0.3-0t64 libspa-0.2-dev \
    libibus-1.0-dev libibus-1.0-5 libglib2.0-dev libglib2.0-0t64 libglib2.0-dev-bin \
    libpcre2-dev zlib1g-dev libmount-dev libblkid-dev "$selinux_dev" libsepol-dev

host_arch=$(dpkg --print-architecture 2>/dev/null || echo amd64)
if [ "$deb_arch" = "$host_arch" ]; then
    apt-get download "$@"
else
    mkdir -p "$work/apt/lists/partial" "$work/apt/cache/archives/partial"
    : > "$work/apt/status"
    case "$deb_arch" in
        loong64)
            printf 'deb [arch=loong64 trusted=yes] https://deb.debian.org/debian forky main\n' > "$work/apt/sources.list"
            ;;
        arm64|riscv64)
            printf 'deb [arch=%s signed-by=/usr/share/keyrings/ubuntu-archive-keyring.gpg] http://ports.ubuntu.com/ubuntu-ports noble main universe\n' "$deb_arch" > "$work/apt/sources.list"
            ;;
        amd64)
            printf 'deb [arch=amd64 signed-by=/usr/share/keyrings/ubuntu-archive-keyring.gpg] http://archive.ubuntu.com/ubuntu noble main universe\n' > "$work/apt/sources.list"
            ;;
    esac
    cat > "$work/apt/apt.conf" <<EOF
APT::Architecture "$deb_arch";
APT::Architectures { "$deb_arch"; };
Dir::Etc::sourcelist "$work/apt/sources.list";
Dir::Etc::sourceparts "-";
Dir::State::lists "$work/apt/lists";
Dir::State::status "$work/apt/status";
Dir::Cache "$work/apt/cache";
Acquire::Languages "none";
EOF
    APT_CONFIG="$work/apt/apt.conf" apt-get update
    APT_CONFIG="$work/apt/apt.conf" apt-get download "$@"
fi

for package in *.deb; do
    dpkg-deb -x "$package" "$out"
done
if [ ! -e "$out/lib" ] && [ -d "$out/usr/lib" ]; then
    ln -s usr/lib "$out/lib"
fi
rm -rf "$work"
