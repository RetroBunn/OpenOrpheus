#!/bin/sh
# Installs OpenOrpheus for Speech Dispatcher, by which Orca and other programs
# speak on Linux, from the folder this script is in (docs/linux.md).
#
#   ./install.sh                for you only, in ~/.local
#   sudo ./install.sh --system  for everyone who uses this computer
#   ./install.sh --uninstall    takes it away again (with --system too, for everyone's)
set -eu

system=0
uninstall=0
for a in "$@"; do
    case $a in
    --system) system=1 ;;
    --uninstall) uninstall=1 ;;
    *)
        echo "Use: ./install.sh [--system] [--uninstall]"
        exit 1
        ;;
    esac
done

fail() {
    echo "$1" >&2
    exit 1
}

here=$(cd "$(dirname "$0")" && pwd)

# Where Speech Dispatcher looks for modules, and where the voices go.
if [ $system = 1 ]; then
    modules=$(pkg-config --variable=modulebindir speech-dispatcher 2>/dev/null || true)
    if [ -z "$modules" ]; then
        for d in /usr/lib/speech-dispatcher-modules /usr/libexec/speech-dispatcher-modules \
            /usr/lib64/speech-dispatcher-modules /usr/lib/*/speech-dispatcher-modules \
            /usr/local/libexec/speech-dispatcher-modules /usr/local/lib/speech-dispatcher-modules; do
            if [ -d "$d" ]; then
                modules=$d
                break
            fi
        done
    fi
    [ -n "$modules" ] || fail "Speech Dispatcher's folder of modules was not found. Is Speech Dispatcher installed?"
    share=/usr/local/share/openorpheus
    [ "$(id -u)" = 0 ] || fail "To install for everyone, run it as root: sudo ./install.sh --system"
else
    [ "$(id -u)" != 0 ] || fail "Run it as yourself, without sudo, or for everyone with: sudo ./install.sh --system"
    data=${XDG_DATA_HOME:-$HOME/.local/share}
    modules=$(dirname "$data")/libexec/speech-dispatcher-modules
    share=$data/openorpheus
fi

if [ $uninstall = 1 ]; then
    rm -f "$modules/sd_openorpheus"
    rm -rf "$share"
    echo "OpenOrpheus was removed. Your settings are still in ${XDG_CONFIG_HOME:-$HOME/.config}/openorpheus."
    exit 0
fi

# The program for this computer
bits=$(getconf LONG_BIT 2>/dev/null || echo 64)
case $(uname -m)-$bits in
x86_64-64) machine=x86_64 ;;
x86_64-32 | i?86-*) machine=i386 ;;
aarch64-64 | arm64-64) machine=aarch64 ;;
*) fail "There is no OpenOrpheus ready made for this computer ($(uname -m)). It can be built from its source: docs/linux.md." ;;
esac
program=$here/bin/$machine/sd_openorpheus
[ -f "$program" ] && [ -d "$here/share/openorpheus/Language" ] || fail "Files are missing beside install.sh. Unpack the whole archive first."

version=$(speech-dispatcher --version 2>/dev/null | sed -n 's/^speech-dispatcher \([0-9.]*\).*/\1/p' | head -n 1)
case $version in
"") echo "Speech Dispatcher was not found. OpenOrpheus needs it, version 0.11 or later." ;;
0.[0-9] | 0.[0-9].* | 0.10 | 0.10.*) fail "This Speech Dispatcher is $version, and OpenOrpheus needs 0.11 or later." ;;
esac

# It must start here before it takes the place of one that does. Its settings
# go to a folder of the trial's own: under sudo they would be root's.
trial=$(mktemp -d)
answer=$(printf 'INIT\nQUIT\n' | XDG_CONFIG_HOME="$trial" OPENORPHEUS_DATA="$here/share/openorpheus" "$program" || true)
rm -rf "$trial"
case $answer in
*"299 OK"*) ;;
*) fail "OpenOrpheus does not start on this system, so nothing was installed." ;;
esac

mkdir -p "$modules" "$(dirname "$share")"
rm -rf "$share.new"
cp -R "$here/share/openorpheus" "$share.new"
rm -rf "$share"
mv "$share.new" "$share"
cp "$program" "$modules/.sd_openorpheus.new"
chmod 755 "$modules/.sd_openorpheus.new"
mv -f "$modules/.sd_openorpheus.new" "$modules/sd_openorpheus"

echo "OpenOrpheus is installed. Speech Dispatcher finds it the next time it starts: log out and in again."
echo "To try it then: spd-say -o openorpheus Hello"
echo "In Orca's preferences, choose openorpheus as the speech synthesizer."

# A configuration that lists its modules leaves the others out.
for conf in "${XDG_CONFIG_HOME:-$HOME/.config}/speech-dispatcher/speechd.conf" /etc/speech-dispatcher/speechd.conf; do
    [ -f "$conf" ] || continue
    if grep -q '^[[:space:]]*AddModule' "$conf" && ! grep -q '^[[:space:]]*AddModule.*sd_openorpheus' "$conf"; then
        echo "Your $conf lists the modules to use, so it needs this line too:"
        echo 'AddModule "openorpheus" "sd_openorpheus" "openorpheus.conf"'
    fi
    break
done
