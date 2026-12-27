#!/bin/sh
set -eu
name='CBdrums.vst3'
legacy='Ballou Drums.vst3'
dest="$HOME/.vst3"
gui=false
if [ -n "${DISPLAY:-}${WAYLAND_DISPLAY:-}" ] && command -v zenity >/dev/null; then gui=true; fi
message() {
    if $gui; then zenity "--$1" --title='CBdrums' --text="$2" --no-markup --width=440
    else printf '%s\n' "$2"; fi
}
fail() { message error "$1"; exit 1; }
[ "$(uname -sm)" = "Linux x86_64" ] || fail "This installer requires Linux x86-64."
[ "$(id -u)" != 0 ] || fail "Run as your regular user without sudo."
prompt="Install $name in $dest?

Close your DAW first. Keep Library and Impulse Responses together. Select Library in CBdrums after setup."
if [ -e "$dest/$name" ] || [ -e "$dest/$legacy" ]; then prompt="$prompt

Existing CBdrums and Ballou Drums plug-ins will be backed up outside the VST3 folder."; fi
if $gui; then message question "$prompt" || exit 0
else
    printf '%s\nInstall [y/N]? ' "$prompt"
    read -r answer
    case "$answer" in y|Y|yes|YES) ;; *) exit 0 ;; esac
fi
mkdir -p "$dest" || fail "Cannot create $dest"
tmp=$(mktemp -d "$dest/.ballou.XXXXXXXX") || fail "Cannot create a temporary folder."
trap 'rm -rf -- "$tmp"' EXIT
line=$(awk '/^__BALLOU_PAYLOAD__$/ {print NR+1; exit}' "$0")
[ -n "$line" ] || fail "Missing installation data."
tail -n +"$line" "$0" | tar -xzf - -C "$tmp" || fail "Cannot extract plug-in. Check the download and disk space."
backup=''
restore() {
    for old in "$name" "$legacy"; do
        if [ -e "$backup/$old" ] || [ -L "$backup/$old" ]; then
            mv -- "$backup/$old" "$dest/" || fail "Restore the previous plug-in from $backup."
        fi
    done
}
for old in "$name" "$legacy"; do
    if [ -e "$dest/$old" ] || [ -L "$dest/$old" ]; then
        if [ -z "$backup" ]; then
            mkdir -p "$HOME/.local/share/CBdrums"
            backup=$(mktemp -d "$HOME/.local/share/CBdrums/backup.XXXXXXXX")
        fi
        if ! mv -- "$dest/$old" "$backup/"; then
            restore
            fail "Cannot back up the previous version."
        fi
    fi
done
if ! mv -- "$tmp/$name" "$dest/"; then
    if [ -n "$backup" ]; then restore; fi
    fail "Could not install the plug-in."
fi
message info "Installed $dest/$name

Add CBdrums as a VST3 instrument in your DAW and select Library.

To uninstall, remove $dest/$name."
exit 0
__BALLOU_PAYLOAD__
