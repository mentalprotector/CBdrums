#!/usr/bin/env bash
# Fourth argument for Windows: from the ZIP root run
# find Library 'Impulse Responses' -type f -printf '%s\t%p\n' > content.tsv
set -euo pipefail
windows=${1:?Pass the Windows .vst3 bundle path}
juce=${2:?Pass the JUCE source directory}
ncw=${3:?Pass the ncw-0.4.0 crate directory}
stage=$(mktemp -d "$PWD/build/installer.XXXXXXXX")
trap 'rm -rf -- "$stage"' EXIT
output="$PWD/build/installers"
mkdir -p "$output" "$stage/src/decoder" "$stage/src/ncw" "$stage/src/JUCE/extras"
cp -r src CMakeLists.txt packaging "$stage/src/"
cp -r decoder/{Cargo.toml,Cargo.lock,src} "$stage/src/decoder/"
cp -r "$ncw"/{src,Cargo.toml,LICENSE-APACHE,LICENSE-MIT} "$stage/src/ncw/"
cp -r "$juce"/{CMakeLists.txt,LICENSE.md,modules} "$stage/src/JUCE/"
cp -r "$juce/extras/Build" "$stage/src/JUCE/extras/"
tar -czf "$stage/Source.tar.gz" -C "$stage/src" .
if [[ "$windows" != --linux-only ]]; then
python3 - "${4:?Pass content.tsv from the release folder}" > "$stage/factory.txt" <<'PY'
import re, sys
files = {}
for line in open(sys.argv[1], encoding="ascii"):
    size, path = line.rstrip("\n").split("\t")
    if not re.fullmatch(r"(Library/Instruments/GC CR CR CN 1 Samples/[\w .-]+\.ncw|Impulse Responses/[\w .-]+\.wav)", path):
        sys.exit(f"Unexpected factory path: {path}")
    if not 0 < int(size) < 2**31 or path.lower() in files:
        sys.exit(f"Invalid or duplicate file: {path}")
    files[path.lower()] = int(size)
    print(path.replace("/", "\\"))
    print(int(size))
if len(files) != 18773 or sum(p.endswith(".wav") for p in files) != 5:
    sys.exit("Expected 18,768 samples and five impulse responses")
PY
makensis -V2 "-DOUTPUT=$output/CBdrums-0.1.10-Windows-x64.exe" \
    "-DBUNDLE=$(realpath "$windows")" "-DSOURCE=$stage/Source.tar.gz" "-DMANIFEST=$stage/factory.txt" packaging/windows.nsi
fi
cp -r 'build/CBdrums_artefacts/Release/VST3/CBdrums.vst3' "$stage/"
cp "$stage/Source.tar.gz" "$stage/CBdrums.vst3/Contents/Resources/"
linux="$output/CBdrums-0.1.10-Linux-x86_64.run"
cat packaging/linux.sh > "$stage/setup.run"
tar -czf - -C "$stage" 'CBdrums.vst3' >> "$stage/setup.run"
chmod +x "$stage/setup.run"
mv "$stage/setup.run" "$linux"
