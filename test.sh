#!/bin/sh
# SPDX-License-Identifier: GPL-2.0-only
# Tests KaiHEN Manager on the host. Needs gcc, python3, unzip, json-c, minizip and
# OpenSSL.
#   sh test.sh KAIHEN_RELEASE_ZIP
set -eu
official=$(realpath "$1")
cd "$(dirname "$0")"
here=$PWD
work=$(mktemp -d)
gcc -std=gnu11 -g -O1 -Wall -Wextra -Wno-deprecated-declarations \
    -Wno-format-truncation -Wno-missing-field-initializers -DSD_ROOT='"sd"' -DMANAGER_VERSION='"1.3.0"' \
    -DMANAGER_REPOSITORY='"test/manager"' -DCATALOG_REPOSITORY='"test/catalog"' -Itests -o "$work/test" \
    tests/host_test.c $(ls source/*.c | grep -v main.c) -lminizip -ljson-c -lcrypto -lm
cd "$work"
mkdir -p release sd/kaihen/bin/hen sd/kaihen/plugins sd/switch
python3 "$here/tests/test_server.py" make-release "$official" 1.0.2 release > /dev/null
python3 "$here/tests/test_server.py" serve release 18099 > /dev/null 2>&1 &
server=$!
# An old shell ends with 0 when a variable is not set.
finished=
proxies=
trap 'kill $server $proxies; rm -rf "$work"; [ "$finished" ] || exit 1' EXIT
sleep 1

reset() {
    echo '{"version": "1.0.0"}' > sd/kaihen/system.json
    echo old > sd/kaihen/bin/hen/main
    echo keep > sd/kaihen/plugins/mine.nso
    echo mine > sd/hbmenu.nro
    echo mine > sd/switch/ounceshell.nro
}
# expect NAME TEXT: runs the update; its last line must contain the text.
expect() {
    result=$(./test update http://127.0.0.1:18099 | tail -1)
    check "$@"
}
# The same for the zips on the SD card's root.
expect_list() {
    result=$(./test list | tail -1)
    check "$@"
}
# expect_zip NAME ZIP keep|delete TEXT
expect_zip() {
    result=$(./test zip "$2" "$3" | tail -1)
    check "$1" "$4"
}
check() {
    case "$result" in
        *"$2"*) echo "ok: $1" ;;
        *) echo "FAILED: $1: $result"; exit 1 ;;
    esac
    [ ! -e sd/kaihen/kaihen-manager ] || { echo "FAILED: $1: files left over"; exit 1; }
}
unchanged() {
    [ "$(cat sd/kaihen/bin/hen/main)" = old ] || { echo "FAILED: HEN changed"; exit 1; }
    grep -q '"1.0.0"' sd/kaihen/system.json
}

reset
expect "installs a newer release" 'result 3 version 1.0.2 locked 1 error ""'
mkdir check
(cd check && unzip -q ../release/kaiHEN-1.0.2.zip)
cmp check/bootstrap.bin sd/kaihen/bin/bootstrap.bin
diff -r check/sdcard/kaihen sd/kaihen | grep -v '^Only in sd' && { echo "FAILED: files differ"; exit 1; }
[ "$(cat sd/kaihen/plugins/mine.nso)" = keep ]
[ "$(cd sd && find . -type f -not -path './kaihen/*' -not -path '*/backups/*' | sort | xargs echo)" = "./config/kaihen-manager/state.json ./hbmenu.nro ./switch/ounceshell.nro" ]
cmp check/sdcard/hbmenu.nro sd/hbmenu.nro
[ "$(cat sd/switch/ounceshell.nro)" = mine ]
echo "ok: changes only kaiHEN's own files, hbmenu and this app's record"
expect "is up to date afterwards" 'result 1 version 1.0.2'

# installed VERSION TEXT: what the update to 1.0.2 does with it.
installed() {
    reset
    echo "{\"version\": \"$1\"}" > sd/kaihen/system.json
    expect "$1 is installed" "$2"
}
installed 20261201 'result 3 version 1.0.2'
installed 20261201.1 'result 3 version 1.0.2'
installed 0.9.9 'result 3 version 1.0.2'
installed dev 'result 3 version 1.0.2'
installed 1.0.10 'result 1 version 1.0.2'
installed 1.1.0 'result 1 version 1.0.2'
installed 2.0.0 'result 1 version 1.0.2'

rm -rf sd/*
mkdir -p sd/kaihen/bin/hen sd/kaihen/plugins sd/switch
reset
cp release/kaiHEN-1.0.2.zip sd/switch
echo other > sd/kaiHEN-1.0.1.zip
(cd sd && python3 -m zipfile -c kaiHEN-notes.zip hbmenu.nro)
expect_list "finds no zip outside the root or without kaiHEN" 'count 0'
python3 "$here/tests/test_server.py" make-release "$official" 1.0.3 sd > /dev/null
python3 "$here/tests/test_server.py" make-release "$official" 1.0.10 sd > /dev/null
mv sd/kaiHEN-1.0.10.zip "sd/any name.ZIP"
python3 - "$official" <<'EOF'
import sys, zipfile
# The kaihen folder in other places, and a zip of another kaiHEN.
with zipfile.ZipFile("release/kaiHEN-1.0.2.zip") as a, \
        zipfile.ZipFile("sd/bare.zip", "w") as bare, zipfile.ZipFile("sd/deep.zip", "w") as deep:
    for e in a.infolist():
        d = a.read(e)
        deep.writestr("a/b/" + e.filename, d)
        if e.filename.startswith("sdcard/"): bare.writestr(e.filename[7:], d)
        if e.filename == "bootstrap.bin":
            bare.writestr("kaihen/bin/bootstrap.bin", d)
            bare.writestr(e.filename, d)
with zipfile.ZipFile(sys.argv[1]) as a, zipfile.ZipFile("sd/old.zip", "w") as old:
    for e in a.infolist():
        d = a.read(e)
        if e.filename.endswith("system.json"):
            d = b'{"version": "20261130"}'
        old.writestr(e, d)
EOF
result=$(./test list | grep '^\[' | sort | xargs -d '\n' echo)
check "lists every kaiHEN zip by its contents" "[any name.ZIP] 1.0.10 latest [bare.zip] 1.0.2 [deep.zip] 1.0.2 [kaiHEN-1.0.3.zip] 1.0.3 [old.zip] 20261130 older restart"
result=$(./test list | grep '^\[' | head -1)
check "puts the latest first" 'any name.ZIP'
for name in bare deep; do
    expect_zip "installs $name.zip and keeps it" $name.zip keep 'result 3 version 1.0.2 locked 1 error ""'
    [ -e sd/$name.zip ]
    cmp check/bootstrap.bin sd/kaihen/bin/bootstrap.bin
    cmp check/sdcard/hbmenu.nro sd/hbmenu.nro
    ./test reload | grep -q yes
    diff -r check/sdcard/kaihen sd/kaihen | grep -v '^Only in sd' && { echo "FAILED: files differ"; exit 1; }
    reset
done
expect_zip "installs one that needs a restart" old.zip keep 'result 3 version 20261130 locked 1 error ""'
./test reload | grep -q no
before=$(ls sd/*.zip sd/*.ZIP | sort -u | wc -l)
expect_zip "installs the chosen zip and deletes it" kaiHEN-1.0.3.zip delete 'result 3 version 1.0.3 '
[ ! -e sd/kaiHEN-1.0.3.zip ]
[ "$(ls sd/*.zip sd/*.ZIP | sort -u | wc -l)" = $((before - 1)) ]
[ "$(cat sd/switch/ounceshell.nro)" = mine ]
echo "ok: deletes only that zip"
reset
python3 - <<'EOF'
import zipfile
path = "sd/deep.zip"
at = zipfile.ZipFile(path).getinfo("a/b/sdcard/kaihen/bin/hen/main").header_offset + 5000
with open(path, "r+b") as f:
    f.seek(at); byte = f.read(1); f.seek(at); f.write(bytes([byte[0] ^ 255]))
EOF
expect_zip "refuses a damaged zip and keeps it" deep.zip delete 'could not be unpacked'
[ -e sd/deep.zip ]
unchanged

rm -rf sd/*
mkdir -p sd/kaihen/bin/hen sd/kaihen/plugins sd/switch
reset
# A file where a folder is needed stops the installation halfway.
echo file > sd/kaihen/lib
cp -r sd before
expect "puts the old files back" 'The old ones were put back'
find sd -type d -empty -delete
# Only this app's own backup is new.
diff -r -x config before sd
echo "ok: nothing changed"

rm -rf sd/*
mkdir -p sd/kaihen/bin/hen sd/kaihen/plugins sd/switch
reset
rm release/*
cp "$official" release/kaiHEN-1.0.2.zip
expect "installs a release whose zip says another version" 'result 3 version 1.0.2 locked 1 error ""'
grep -q '"version": "1.0.2"' sd/kaihen/system.json
grep -q '"components"' sd/kaihen/system.json
./test reload | grep -q no
expect "and knows it afterwards" 'result 1 version 1.0.2'
reset
# without FILE [TEXT]: the release's zip, without that file or with another text in it.
without() {
    python3 - "$official" "$@" <<'EOF'
import sys, zipfile
with zipfile.ZipFile(sys.argv[1]) as a, zipfile.ZipFile("release/kaiHEN-1.0.2.zip", "w") as b:
    for e in a.infolist():
        if e.filename != sys.argv[2]: b.writestr(e, a.read(e))
        elif len(sys.argv) > 3: b.writestr(e, sys.argv[3])
EOF
}
without sdcard/kaihen/bin/hen/main
expect "refuses a zip without HEN" 'kaiHEN-1.0.2.zip has no kaiHEN in it. Nothing was changed.'
unchanged
for text in '' '{"hen_reload": 1}' '["odd"]' '{ broken'; do
    without sdcard/kaihen/system.json ${text:+"$text"}
    expect "installs a zip whose system.json is '$text'" 'result 3 version 1.0.2 locked 1 error ""'
    grep -q '"version": "1.0.2"' sd/kaihen/system.json
    reload=no
    if [ "$text" = '{"hen_reload": 1}' ]; then reload=yes; fi
    [ "$(./test reload)" = $reload ]
    expect "and knows it afterwards" 'result 1 version 1.0.2'
    reset
done
# The same from the SD card, where only the zip's name can say the version.
without sdcard/kaihen/system.json
for name in kaiHEN-20261219.1.zip kaihen_1_1.zip kaihen110.zip mine.zip; do
    cp release/kaiHEN-1.0.2.zip sd/$name
done
result=$(./test list | grep '^\[' | sort | tr '\n' ' ')
check "lists zips without system.json" "[kaiHEN-20261219.1.zip] 20261219.1 older restart [kaihen110.zip] unknown restart [kaihen_1_1.zip] 1.1 latest restart [mine.zip] unknown restart "
# Only deleting one.
cp sd/mine.zip sd/other.zip
cp -r sd/kaihen before-zip
result=$(./test zip other.zip only-delete)
check "deletes a zip" deleted
[ ! -e sd/other.zip ]
result=$(./test list | grep '^\[' | sed 's/\].*/]/' | sort | tr '\n' ' ')
check "and no other one" "[kaiHEN-20261219.1.zip] [kaihen110.zip] [kaihen_1_1.zip] [mine.zip] "
diff -r before-zip sd/kaihen
# Not for root, who may delete anything.
if [ "$(id -u)" != 0 ]; then
    chmod 555 sd
    result=$(./test zip mine.zip only-delete)
    check "says when it cannot delete one" "not deleted"
    chmod 755 sd
    [ -f sd/mine.zip ]
fi
rm -r before-zip
expect_zip "installs one of an unknown version" mine.zip delete 'result 3 version unknown locked 1 error ""'
grep -q '"version": "unknown"' sd/kaihen/system.json
[ "$(./test reload)" = no ]
result=$(./test list | grep '^\[' | sort | tr '\n' ' ')
check "does not call another unknown one installed" "[kaihen110.zip] unknown restart "
expect "updates from it" 'result 3 version 1.0.2 locked 1 error ""'
rm sd/*.zip
reset
python3 - "$official" <<'EOF'
import sys, zipfile
with zipfile.ZipFile(sys.argv[1]) as a, zipfile.ZipFile("release/kaiHEN-1.0.2.zip", "w") as b:
    for e in a.infolist():
        d = a.read(e)
        if e.filename.endswith("system.json"): d = b'{"version": "1.0.2"}'
        b.writestr(e, d)
EOF
python3 - release/kaiHEN-1.0.2.zip bad.zip <<'EOF'
import sys, zipfile
with zipfile.ZipFile(sys.argv[1]) as a, zipfile.ZipFile(sys.argv[2], "w") as b:
    for e in a.infolist(): b.writestr(e, a.read(e))
    b.writestr("sdcard/kaihen/../../../../escaped", "x")
EOF
expect "installs a HEN without hot reload" 'result 3 version 1.0.2 locked 1 error ""'
./test reload | grep -q no
reset
mv bad.zip release/kaiHEN-1.0.2.zip
expect "refuses a path outside the SD card" 'could not be unpacked'
[ ! -e escaped ] && [ ! -e ../escaped ] && [ ! -e sd/escaped ]
unchanged
rm release/*
expect "reports a server error" 'error 404'
unchanged

# Several sources. publish OWNER VERSION TIME [FILE]: a release with its own HEN.
rm -rf sd/*
mkdir -p sd/kaihen/bin/hen sd/kaihen/plugins sd/switch
reset
publish() {
    file=release/$1/kaihen/${4:-kaiHEN-$2.zip}
    mkdir -p "release/$1/kaihen"
    python3 - "$official" "$file" "$1" "$2" <<'EOF'
import sys, zipfile
official, target, owner, version = sys.argv[1:]
with zipfile.ZipFile(official) as a, zipfile.ZipFile(target, "w") as b:
    for e in a.infolist():
        d = a.read(e)
        if e.filename.endswith("system.json"):
            d = b'{"version": "%s", "hen_reload": 1}' % version.encode()
        if e.filename.endswith("bin/hen/main"): d = f"{owner} {version}".encode()
        if e.filename.endswith("bootstrap.bin"):
            # Forks have it in other places.
            d = f"boot {owner} {version}".encode()
            if owner == "SeanHeuc":
                b.writestr("sdcard/kaihen/bootstrap.bin", d)
                continue
        b.writestr(e, d)
EOF
    touch -t "$3" "$file"
}
server_url=http://127.0.0.1:18099
# run TEXT-NAME TEXT COMMAND...: the command's last line must contain the text.
run() {
    name=$1 text=$2
    shift 2
    result=$(./test "$@" | tail -1)
    check "$name" "$text"
}
rows() {
    result=$(./test releases $server_url | grep '^\[' | tr '\n' ' ')
}
publish ouncebrew 20261201.1 202612010900
publish SeanHeuc 20261219.1 202612190900
publish SeanHeuc 20261127.1 202611280900
publish SeanHeuc 20261208.1 202612080900
publish SeanHeuc 20261208.1 202612080900 kaiHEN-20261208.1-variant.zip
publish SeanHeuc 20261220 202612200900
touch release/SeanHeuc/kaihen/20261220.pre
# A release that also has another version's zip.
echo kaiHEN-20261208.1.zip > release/SeanHeuc/kaihen/20261219.1.also
publish Ben216k 20261227.chlorine 202612280900
publish Ben216k 20261201.1.sysprog 202612020900
mkdir -p release/empty/kaihen

run "starts with the official source" 'count 3 chosen ouncebrew/kaihen' sources
grep -q '^# OWNER/NAME' sd/config/kaihen-manager/sources.txt
printf '\357\273\277https://github.com/One/kaihen.git\r\n  empty/kaihen # mine\r\n%s\n' \
    'www.github.com/Two/ok.name/releases' 'seanheuc/KAIHEN' 'no-slash' '../..' 'a/..' '/x' 'x/' \
    'b@d/name' '#off/kaihen' 'gone/kaihen' > sd/config/kaihen-manager/sources.txt
result=$(./test sources | tr '\n' ' ')
check "reads the user's sources" "ouncebrew/kaihen official SeanHeuc/kaihen Ben216k/kaihen One/kaihen added empty/kaihen added Two/ok.name added gone/kaihen added count 7 "

echo '{"version": "20261130"}' > sd/kaihen/system.json
run "chooses a source" saved choose SeanHeuc/kaihen
run "keeps the choice" 'chosen SeanHeuc/kaihen' sources
rows
check "lists its releases, the newest first" "[kaiHEN-20261220.zip] 20261220 pre [kaiHEN-20261219.1.zip] 20261219.1 latest [kaiHEN-20261208.1.zip] 20261208.1 [kaiHEN-20261208.1-variant.zip] 20261208.1 "
case "$result" in *20261127*) echo "FAILED: lists a release that is too old"; exit 1 ;; esac
run "does not know who made the installed one" '20261130 from unknown' installed
expect "installs its latest release" 'result 3 version 20261219.1 locked 1 error ""'
run "knows where the installed one is from" '20261219.1 from SeanHeuc/kaihen' installed
[ "$(cat sd/kaihen/bin/hen/main)" = "SeanHeuc 20261219.1" ]
[ "$(cat sd/kaihen/bootstrap.bin)" = "boot SeanHeuc 20261219.1" ]
expect "is up to date with that source" 'result 1 version 20261219.1'
run "installs an older one" 'result 3 version 20261208.1 locked 1 error ""' \
    install $server_url kaiHEN-20261208.1.zip
rows
check "marks only the installed zip" "[kaiHEN-20261220.zip] 20261220 pre [kaiHEN-20261219.1.zip] 20261219.1 latest [kaiHEN-20261208.1.zip] 20261208.1 installed [kaiHEN-20261208.1-variant.zip] 20261208.1 "
run "offers the newer one again" 'result 2 source SeanHeuc/kaihen version 20261219.1 error' check $server_url
# What the menu says after the look for updates.
run "finds it beside the menu too" 'found 20261219.1 2 SeanHeuc/kaihen error ""' latest $server_url SeanHeuc/kaihen
run "and another source's release" 'found 20261227.chlorine 2 Ben216k/kaihen error ""' latest $server_url Ben216k/kaihen
run "and says why it finds none" 'nothing  -1  error "empty/kaihen has no releases' latest $server_url empty/kaihen
# What to do before the console goes online comes with every error of an offline one.
offline() { # offline NAME FIRST_LINE SERVER
    result=$(./test latest "$3" SeanHeuc/kaihen | tr '\n' ' ')
    check "$1" "$2"
    check "and warns to block Nintendo first" 'set the DNS to 90DNS or a private DNS that blocks Nintendo'
    check "and where to read how" 'gitlab.com/a/90dns"'
}
offline "also when the console is offline" 'nothing  -1  error "Could not connect' http://127.0.0.1:18098
offline "or finds no server" 'error "no-such-host.invalid was not found. Is the console online?' http://no-such-host.invalid
result=$(./test latest $server_url empty/kaihen)
case "$result" in *90DNS*) echo "FAILED: warns about the DNS when online"; exit 1 ;; esac
echo "ok: does not warn when the server answers"
# The proxy of the console's internet settings. It writes down what it is asked.
python3 "$here/tests/proxy.py" 18097 > proxy.log 2>&1 &
proxies=$!
python3 "$here/tests/proxy.py" 18096 name:pass:word > login.log 2>&1 &
proxies="$proxies $!"
sleep 1
proxied() { # proxied NAME TEXT PROXY SERVER
    result=$(TEST_PROXY=$3 ./test latest "$4" SeanHeuc/kaihen | tr '\n' ' ')
    check "$1" "$2"
}
found='found 20261219.1 2 SeanHeuc/kaihen error ""'
proxied "asks through the proxy" "$found" 127.0.0.1:18097 $server_url
grep -q "^GET $server_url/repos/SeanHeuc/kaihen/releases.* login=None$" proxy.log
proxied "which looks up the server's name itself" 'no-such-host.invalid answered with error 502' \
    127.0.0.1:18097 http://no-such-host.invalid
proxied "with a name and password" "$found" 127.0.0.1:18096:name:pass:word $server_url
proxied "and says when these are wrong" 'proxy 127.0.0.1 did not accept the name and password' \
    127.0.0.1:18096:name:other $server_url
proxied "also for a secure address" 'proxy 127.0.0.1 did not accept the name and password' \
    127.0.0.1:18096 https://secure.invalid
# There is no TLS on the host, so it ends after the tunnel is open.
proxied "opens a tunnel for a secure address" 'No secure connection to secure.invalid' \
    127.0.0.1:18096:name:pass:word https://secure.invalid
grep -q '^CONNECT secure.invalid:443 login=name:pass:word$' login.log
proxied "says when the proxy refuses that" 'The proxy 127.0.0.1 refused the connection (403)' \
    127.0.0.1:18097 https://refused.invalid
proxied "never goes past a proxy that is off" 'Could not connect to the proxy 127.0.0.1:18095' \
    127.0.0.1:18095 $server_url
proxied "or was not found" 'The proxy no-proxy.invalid was not found' no-proxy.invalid:1 $server_url
proxied "or has no port" "proxy in the console's internet settings is not valid" 127.0.0.1 $server_url
run "and leaves the choice as it is" 'chosen SeanHeuc/kaihen' sources
# Release notes.
run "has no notes when there are none" 'bytes 0' notes $server_url kaihen
printf '## What changed\r\n\r\n- **Faster** start\r\n' > release/SeanHeuc/kaihen/20261219.1.notes
result=$(./test notes $server_url kaihen | tail -4 | tr '\n' '|')
check "reads a release's notes" '#What changed|• Faster start|bytes 30|'
run "installs a prerelease" 'result 3 version 20261220 ' install $server_url kaiHEN-20261220.zip
run "does not go back from it" 'result 1 source SeanHeuc/kaihen version 20261219.1 older' check $server_url

./test choose ouncebrew/kaihen > /dev/null
run "offers another source's release, also with a lower version" \
    'result 2 source ouncebrew/kaihen version 20261201.1 error' check $server_url
expect "changes the source" 'result 3 version 20261201.1'
run "knows the new source" '20261201.1 from ouncebrew/kaihen' installed
[ "$(cat sd/kaihen/bin/bootstrap.bin)" = "boot ouncebrew 20261201.1" ]
[ "$(cat sd/kaihen/bootstrap.bin)" = "boot ouncebrew 20261201.1" ]
./test choose SeanHeuc/kaihen > /dev/null
run "changes back" 'result 3 version 20261208.1 ' install $server_url kaiHEN-20261208.1-variant.zip
[ "$(cat sd/kaihen/bin/bootstrap.bin)" = "boot SeanHeuc 20261208.1" ]
[ "$(cat sd/kaihen/bootstrap.bin)" = "boot SeanHeuc 20261208.1" ]
echo "ok: leaves no other source's bootstrap.bin"
./test choose ben216k/kaihen > /dev/null
expect "installs a version with a name" 'result 3 version 20261227.chlorine locked 1 error ""'

# The same version with another HEN: something else installed it.
echo other > sd/kaihen/bin/hen/main
run "notices a kaiHEN that it did not install" '20261227.chlorine from unknown' installed
rows
check "only compares versions then" "[kaiHEN-20261227.chlorine.zip] 20261227.chlorine latest same [kaiHEN-20261201.1.sysprog.zip] 20261201.1.sysprog older "
expect "and is up to date" 'result 1 version 20261227.chlorine'
expect_after_zip() {
    ./test install $server_url kaiHEN-20261227.chlorine.zip > /dev/null
    cp release/SeanHeuc/kaihen/kaiHEN-20261219.1.zip sd/mine.zip
    ./test zip mine.zip delete > /dev/null
    run "does not guess the source of a zip" '20261219.1 from unknown' installed
}
expect_after_zip

# 1.0.0, whose zip has another kind of name.
cp -r sd sd-before
# Like the real one, it has the system.json of an older version without hot reload.
publish ouncebrew 20261201.1 202612291900 kaihen_1_0_0.zip
python3 "$here/tests/nso.py" reload-hen packed '' /kaihen/hen-reload.txt
python3 - release/ouncebrew/kaihen/kaihen_1_0_0.zip <<'EOF'
import sys, zipfile
with zipfile.ZipFile(sys.argv[1]) as a: files = [(e, a.read(e)) for e in a.infolist()]
with zipfile.ZipFile(sys.argv[1], "w", zipfile.ZIP_DEFLATED) as b:
    for e, d in files:
        if e.filename.endswith("system.json"): d = b'{"version": "20261201.1", "components": []}'
        if e.filename.endswith("bin/hen/main"): d = open("reload-hen", "rb").read()
        b.writestr(e, d)
EOF
touch -t 202612291900 release/ouncebrew/kaihen/kaihen_1_0_0.zip
echo kaihen_1_0_1.zip > release/ouncebrew/kaihen/1.0.0.also
cp release/ouncebrew/kaihen/kaihen_1_0_0.zip release/ouncebrew/kaihen/kaihen_1_0_1.zip
touch -t 202612290800 release/ouncebrew/kaihen/kaihen_1_0_1.zip
./test choose ouncebrew/kaihen > /dev/null
rows
check "finds the zip of 1.0.0 and not another version's in it" "[kaihen_1_0_0.zip] 1.0.0 latest [kaihen_1_0_1.zip] 1.0.1 [kaiHEN-20261201.1.zip] 20261201.1 older "
rm release/ouncebrew/kaihen/1.0.0.also release/ouncebrew/kaihen/kaihen_1_0_1.zip
run "offers 1.0.0 over a version with a date" \
    'result 2 source ouncebrew/kaihen version 1.0.0 error ""' check $server_url
cp release/ouncebrew/kaihen/kaihen_1_0_0.zip sd/kaihen_1_0_0.zip
result=$(./test list | grep '^\[' | tr '\n' '|')
check "knows its version on the SD card too" '[kaihen_1_0_0.zip] 1.0.0 latest|'
expect "installs 1.0.0" 'result 3 version 1.0.0 locked 1 error ""'
cmp reload-hen sd/kaihen/bin/hen/main
[ "$(./test reload)" = yes ]
echo "ok: and sees that kaiHEN can reload into it"
run "knows where 1.0.0 is from" '1.0.0 from ouncebrew/kaihen' installed
expect "is up to date with 1.0.0" 'result 1 version 1.0.0'
reset
run "installs 1.0.0 from the SD card" 'result 3 version 1.0.0 locked 1 error ""' zip kaihen_1_0_0.zip delete
[ "$(./test reload)" = yes ]
grep -q '"version": "1.0.0"' sd/kaihen/system.json
publish ouncebrew 1.0.1 202612292000
run "does not warn after 1.0.0" \
    'result 2 source ouncebrew/kaihen version 1.0.1 error ""' check $server_url
rm release/ouncebrew/kaihen/kaihen_1_0_0.zip release/ouncebrew/kaihen/kaiHEN-1.0.1.zip
rm -rf sd
mv sd-before sd

# Releases with names that say little: what is in the zip decides.
# odd TAG FILE...: the only release has these files.
rm -rf release/One
mkdir -p release/One/kaihen
printf 'One/kaihen\n' > sd/config/kaihen-manager/sources.txt
odd() {
    rm -f release/One/kaihen/*.release
    tag=$1
    shift
    printf '%s\n' "$@" > "release/One/kaihen/$tag.release"
}
cp -r sd sd-before
reset
publish One 1.1.0 202612300900
hen=release/One/kaihen/kaiHEN-1.1.0.zip
for name in kaihen110 release kaiHEN-1.0.0; do cp $hen release/One/kaihen/$name.zip; done
(cd sd && python3 -m zipfile -c ../release/One/kaihen/docs.zip hbmenu.nro)
echo text > release/One/kaihen/kaihen.txt
./test choose One/kaihen > /dev/null
odd 1.1.0 docs.zip kaiHEN-1.0.0.zip release.zip kaihen.txt
rows
check "lists every zip when no name fits, kaiHEN's first" "[kaiHEN-1.0.0.zip] 1.1.0 latest [docs.zip] 1.1.0 [release.zip] 1.1.0 "
odd 1.1.0 docs.zip kaiHEN-1.0.0.zip release.zip kaiHEN-1.1.0.zip
rows
check "and only the one that fits otherwise" "[kaiHEN-1.1.0.zip] 1.1.0 latest "
for name in kaihen110 release; do
    odd 1.1.0 $name.zip
    run "finds $name.zip" 'result 2 source One/kaihen version 1.1.0 error ""' check $server_url
    expect "installs it" 'result 3 version 1.1.0 locked 1 error ""'
    [ "$(cat sd/kaihen/bin/hen/main)" = "One 1.1.0" ]
    expect "and is up to date" 'result 1 version 1.1.0'
    reset
done
odd 1.1.0 docs.zip
expect "refuses another zip after a look into it" 'docs.zip has no kaiHEN in it. Nothing was changed.'
unchanged
# Tags such as v1.1.0 and 1.1.
for name in kaiHEN-1.1.0 kaiHEN-v1.1.0; do
    [ -e release/One/kaihen/$name.zip ] || cp $hen release/One/kaihen/$name.zip
    odd v1.1.0 $name.zip docs.zip
    rows
    check "finds $name.zip for v1.1.0" "[$name.zip] 1.1.0 latest "
    run "and that it is newer" 'result 2 source One/kaihen version 1.1.0 error ""' check $server_url
done
echo '{"version": "v1.1.0"}' > sd/kaihen/system.json
run "knows v1.1.0 when it is installed" 'result 1 source One/kaihen version 1.1.0 ' check $server_url
# tag INSTALLED TAG RESULT: whether TAG is offered in place of INSTALLED.
tag() {
    odd "$2" kaihen.zip
    echo "{\"version\": \"$1\"}" > sd/kaihen/system.json
    run "$2 after $1: $3" "result $3 source One/kaihen version ${2#v} " check $server_url
}
cp $hen release/One/kaihen/kaihen.zip
tag 1.0.0 1.1 2
tag 1.0.0 v1.1 2
tag 1.1 1.1.0 1
tag 1.1.0 1.1 1
tag 1.2.0 v1.1 1
tag 20261219.1 1.1 2
tag 1.0.0 1.0.0.1 2
tag 1.0.0.1 1.0.0 1
tag 20261201.1 20261201.1.1 2
tag 1.0.0 stable 2
tag stable stable 1
rm -rf sd release/One
mv sd-before sd

printf 'empty/kaihen\ngone/kaihen\n' > sd/config/kaihen-manager/sources.txt
./test choose empty/kaihen > /dev/null
run "says that a source has no release" 'empty/kaihen has no kaiHEN release' releases $server_url
./test choose gone/kaihen > /dev/null
run "says that a source does not exist" 'gone/kaihen has no releases, or is not on GitHub' releases $server_url
rm sd/config/kaihen-manager/sources.txt
run "uses the first source when the chosen one is gone" 'chosen ouncebrew/kaihen' sources
echo '{ broken' > sd/config/kaihen-manager/state.json
run "starts again after a damaged file" 'chosen ouncebrew/kaihen' sources
run "and can save again" saved choose SeanHeuc/kaihen
run "and keeps it" 'chosen SeanHeuc/kaihen' sources
mv sd/config/kaihen-manager/state.json sd/config/kaihen-manager/state.json.new
run "survives a power cut while saving" 'chosen SeanHeuc/kaihen' sources
[ "$(cat sd/kaihen/plugins/mine.nso)" = keep ]
[ "$(cat sd/switch/ounceshell.nro)" = mine ]
echo "ok: the user's own files stay"

# Nintendo's blacklist. These lists have its format, with made-up versions of the
# system's, and the records that switchbrew.org describes for the download 13.
record() { # record ID TYPE [MORE]
    printf '{"application_id": "0x%s", "function_id": "Launch", "type": "%s"%s}' "$1" "$2" "${3-}"
}
list_of() { # list_of FILE VERSION RECORDS [FORMAT]
    printf '{"compatibility_version": %s, "version": %s, "records": [%s]}' "${4-1}" "$2" "$3" > "$1"
}
up_to='SystemUpdateRequired'
last=', "system": {"major": 23, "minor": 0, "micro": 1}'
smile=0100c9100b06a000
civ=0100c3601518c000
seedsow_demo=010042d022aea000
minecraft=0100d71004694000
other=$(record 0100f2c0115b6000 ApplicationUpdateRequired ', "application": {"version": 393216}')
november="$other, $(record $smile $up_to "$last"), $(record 0100b4b00f9f6000 $up_to "$last"),
    $(record $civ ApplicationUpdateRequired ', "application": {"version": 1638400}'),
    $(record $civ $up_to "$last")"
list_of system.json 10 "$other"
list_of november.json 13 "$november"
fine='SmileBASIC: allowed | Civ 7: allowed | Seedsow: allowed | Minecraft: allowed | fine'
unknown='SmileBASIC: unknown | Civ 7: unknown | Seedsow: unknown | Minecraft: unknown | warns'
two='SmileBASIC: blocked | Civ 7: blocked | Seedsow: allowed | Minecraft: allowed | warns'
# run_line LINE NAME TEXT COMMAND...: as run, about another line than the last.
run_line() {
    line=$1; name=$2; text=$3; shift 3
    result=$(./test "$@" | sed -n "${line}p")
    check "$name" "$text"
}
run_line 1 "sees that no game is blocked" "10 | $fine" blacklist system.json none 10 23.0.1
run "and asks for the restart as usual" 'Restart the console to use it.' blacklist system.json none 10 23.0.1
run_line 1 "sees the games that the console's download blocks" "13 | $two" blacklist system.json november.json 10 23.0.1
run_line 2 "says why, and that it is for the next start" \
    'SmileBASIC: blocked up to system 23.0.1/Civ 7: blocked up to system 23.0.1/Seedsow: allowed/Minecraft: allowed/The console still uses list 10. This one counts after a restart.' \
    blacklist system.json november.json 10 23.0.1
run_line 2 "or that it is in use" 'The console downloaded this list by itself.' blacklist system.json november.json 13 23.0.1
run "warns against the restart" 'It needs a restart of the console./Blocked: SmileBASIC, Civ 7/Do not restart the console if you start kaiHEN with a blocked game.' \
    blacklist system.json november.json 13 23.0.1
run_line 1 "knows which systems are blocked" "13 | $two" blacklist system.json november.json 13 23.0.0
run_line 1 "and which are not" '13 | SmileBASIC: allowed | Civ 7: blocked | Seedsow: allowed' blacklist system.json november.json 13 23.5.0
run_line 2 "says when only the game is too old" 'Civ 7: blocked without an update of the game/' blacklist system.json november.json 13 23.5.0
run_line 1 "calls a game blocked when the system is not known" "13 | $two" blacklist system.json november.json 13 unknown
list_of same.json 10 "$november"
run_line 1 "ignores a download that is not newer, as the console does" "10 | $fine" blacklist system.json same.json 10 23.0.1
list_of empty.json 14 ""
run_line 1 "uses a newer one that blocks nothing" "14 | $fine" blacklist november.json empty.json 13 23.0.1
list_of demo.json 15 "$(record $seedsow_demo Prohibited), $(record $minecraft NewKind)"
run_line 1 "sees the others too" '15 | SmileBASIC: allowed | Civ 7: allowed | Seedsow: blocked | Minecraft: blocked | warns' blacklist system.json demo.json 10 23.0.1
run_line 2 "says that it is only the demo" 'Seedsow: demo blocked/Minecraft: blocked/' blacklist system.json demo.json 10 23.0.1
sed 's/"Launch"/"LocalNetworkMode"/g' demo.json > local.json
run_line 1 "leaves out what is not about the start" "15 | $fine" blacklist system.json local.json 10 23.0.1
sed 's/application_id/program_id/g' demo.json > program.json
run_line 1 "knows a game by its program too" 'Seedsow: blocked | Minecraft: blocked' blacklist system.json program.json 10 23.0.1
# What could not be read is never allowed.
run_line 1 "does not know without any list" "0 not found | $unknown" blacklist gone.json gone.json 0 23.0.1
run_line 2 "says so" 'SmileBASIC: unknown/Civ 7: unknown/Seedsow: unknown/Minecraft: unknown/' blacklist gone.json gone.json 0 23.0.1
run "also about the restart" 'The blacklist could not be read: a console restart might block kaiHEN.' blacklist gone.json gone.json 0 23.0.1
run_line 1 "nor when the download could not be read" "10 | $unknown" blacklist system.json gone.json 10 23.0.1
run_line 1 "nor without the system's own" "14 | $unknown" blacklist gone.json empty.json 14 23.0.1
run_line 1 "but still sees a blocked game then" '13 | SmileBASIC: blocked | Civ 7: blocked | Seedsow: unknown' blacklist gone.json november.json 13 23.0.1
run_line 1 "nor when the console uses a newer one" "10 | $unknown" blacklist system.json none 13 23.0.1
head -c 300 november.json > half.json
run_line 1 "nor with a damaged one" "10 | $unknown" blacklist system.json half.json 10 23.0.1
list_of future.json 20 "" 2
run_line 1 "nor with a format of the future" "10 | $unknown" blacklist system.json future.json 10 23.0.1
for text in '' '[]' 'null' '{"compatibility_version": 1, "version": 20}' \
    '{"compatibility_version": 1, "version": 20, "records": {}}' \
    '{"compatibility_version": 1, "version": -1, "records": []}'; do
    printf '%s' "$text" > odd.json
    result=$(./test blacklist system.json odd.json 10 23.0.1 | head -1)
    case "$result" in "10 | $unknown") ;; *) echo "FAILED: odd list $text: $result"; exit 1 ;; esac
done
echo '{"compatibility_version": 1, "version": 20, "records": [null, 5, "x", [], {}, {"application_id": 5},
    {"application_id": "0x'$smile'", "function_id": 5, "type": 5, "system": 5},
    {"application_id": "0x'$minecraft'", "function_id": "Launch", "type": "SystemUpdateRequired"}]}' > odd.json
run_line 1 "survives odd lists and records" '20 | SmileBASIC: blocked | Civ 7: allowed | Seedsow: allowed | Minecraft: blocked | warns' \
    blacklist system.json odd.json 10 23.0.1

# The menu: left, right, up and down from each button, then what a finger touches.
run "moves through a row's buttons" \
    '126:111 112 123 234 345 456 566 6:111 112 122 222 222 222 222 3:001 011 111 111 111 111 111 102:111 112 125 225 255 256 566 64:666 666 666 666 666 666 666 0:000 111 222 333 444 555 666 123456-1-16-101-1 2@160 -1@242 3@250 -1@332 4@384 -1@466 5@474 -1@556 6@564 -1@646  4@160 -1@242 5@250 -1@332 6@340 -1@422 ' \
    controls
run "moves through the menu" '0102 0113 2304 2315 4526 4537 6746 6757 01234567-1-1-1-1' move

# QR codes. qr.py reads them in its own way.
for length in 0 1 17 18 32 33 53 54 78 79 105 106; do
    text=$(python3 -c "print(('https://github.com/Some_One/kaihen-fork.' * 3)[:$length])")
    result=$(./test qr "$text" | python3 "$here/tests/qr.py")
    [ "$result" = "$text" ] || { echo "FAILED: QR code of $length bytes: $result"; exit 1; }
done
echo "ok: makes QR codes of all sizes"
run "but none of a text that is too long" 'too long' qr "$(python3 -c 'print("x" * 107)')"

# Release notes: GitHub's Markdown becomes plain lines. "#" stands for a heading.
notes_are() { # notes_are NAME TEXT, with | between the lines; the Markdown is on stdin
    cat > notes.md
    result=$(./test notes notes.md | sed '$d' | tr '\n' '|')
    [ "$result" = "$2|" ] || { echo "FAILED: $1: $result"; exit 1; }
    echo "ok: $1"
}
notes_are "shows headings, lists and paragraphs" \
    '#kaiHEN 1.0.2 — faster|First line|second line||• one|  • two|    • three|• four||1. five' <<'EOF'


## kaiHEN 1.0.2 — faster


First line
second line



- one
  - two
    + three
* four

---

1. five

EOF
notes_are "leaves out the marks in a line" \
    'Bold text, code <name> **kept**, a link and #73, (see this), *not a list*, https://a.b/c, 2*3 hen_ro.h' <<'EOF'
**Bold** text, `code <name> **kept**`, a [link](https://a.b/c?d=1) and [#73](https://a.b), ([see `this`](x)), \*not a list\*, <https://a.b/c>, 2*3 hen_ro.h
EOF
notes_are "keeps what is no mark" '#hashtag|a [b] (c) [d](e|`open |\path #1 ![x|5 > 4 - 3' <<'EOF'
#hashtag
a [b] (c) [d](e
`open ****
\path #1 ![x
5 > 4 - 3
EOF
notes_are "shows boxes, quotes, code and pictures" \
    '#WARNING|It can break.||# not a heading|  - no **list**||A picture' <<'EOF'
<!-- For the authors:
- nothing -->
> [!WARNING]
> It can break.

```sh
# not a heading
  - no **list**
```

![A picture](https://a.b/c.png)
EOF
printf 'a\001b\tc\033[31m\177d\r\n\r\n\r\n  \n' | notes_are "leaves out control characters" 'abc[31md'
printf '' | notes_are "has nothing to show without notes" ''
printf '\n---\n\n' | notes_are "nor when they say nothing" ''
python3 -c 'print("é" * 40000)' > notes.md
result=$(./test notes notes.md | tail -2 | tr '\n' '|')
check "cuts very long notes off, and says so" '#The rest is on GitHub.|bytes 12'
./test notes notes.md | python3 -c 'import sys; sys.stdin.buffer.read().decode()'
echo "ok: not inside a character"

# Backups. original: the kaiHEN that was there before this app.
rm -rf sd/* original
mkdir -p sd/kaihen/bin/hen sd/kaihen/plugins sd/switch
reset
echo '{"version": "20261130"}' > sd/kaihen/system.json
echo "old extra" > sd/kaihen/bin/extra
echo "old boot" > sd/kaihen/bootstrap.bin
cp -r sd/kaihen original
backups=sd/config/kaihen-manager/backups
first=0001-kaiHEN-20261130
# back_to FOLDER: the installed files must be those of the folder, and no others.
# Empty folders do not matter.
back_to() {
    find "$1" sd/kaihen -type d -empty -delete
    diff -r "$1" sd/kaihen || { echo "FAILED: not the same as before"; exit 1; }
}
./test choose SeanHeuc/kaihen > /dev/null
expect "installs over a kaiHEN of unknown origin" 'result 3 version 20261219.1 locked 1 error ""'
run "had backed it up" 'count 1' backups
result=$(./test backups | head -1)
check "describes the backup" "[$first] 20261130 unknown"
cmp $backups/$first/kaihen/bin/hen/main original/bin/hen/main
cmp $backups/$first/kaihen/bootstrap.bin original/bootstrap.bin
[ "$(cat $backups/$first/hbmenu.nro)" = mine ]
[ ! -e $backups/$first/kaihen/plugins ]
echo "ok: has kaiHEN's files as on the SD card, without the plugins"
grep -q 'what is INSIDE' $backups/README.txt
grep -q 'hbmenu.nro beside' $backups/README.txt
# On a computer, as README.txt says: each thing in the backup's kaihen folder
# replaces the one on the SD card, as Finder does it.
cp -r sd/kaihen by-hand
for item in $backups/$first/kaihen/*; do
    name=$(basename "$item")
    [ ! -e "by-hand/$name" ] || mv "by-hand/$name" "replaced-$name"
    cp -r "$item" by-hand/
done
cmp by-hand/bin/hen/main original/bin/hen/main
cmp by-hand/system.json original/system.json
[ "$(cat by-hand/plugins/mine.nso)" = keep ]
echo "ok: a copy by hand works too"
cp -r sd/kaihen newer
echo changed > sd/kaihen/plugins/mine.nso
run "restores it" 'result 3 version 20261130 restart locked 1 error ""' restore $first
[ "$(cat sd/kaihen/plugins/mine.nso)" = changed ]
[ "$(cat sd/hbmenu.nro)" = mine ]
echo keep > sd/kaihen/plugins/mine.nso
back_to original
echo "ok: with exactly the same files, and leaves the plugins alone"
run "does not know its source, as before" '20261130 from unknown' installed
result=$(./test backups | tr '\n' ' ')
check "had backed up the newer one first" "[0002-kaiHEN-20261219.1] 20261219.1 SeanHeuc/kaihen [$first] 20261130 unknown installed count 2 "
run "goes forward again" 'result 3 version 20261219.1 locked 1 error ""' restore 0002-kaiHEN-20261219.1
back_to newer
run "knows its source again" '20261219.1 from SeanHeuc/kaihen' installed
expect "and is up to date" 'result 1 version 20261219.1'
run "makes no second backup of the same files" 'count 2' backups
run "says so" 'made 20261219.1 again error ""' backup

printf x >> sd/kaihen/bin/extra2
run "backs up a changed kaiHEN" 'made 20261219.1 error ""' backup
run "as another one" 'count 3' backups
cp -r sd/kaihen newer2
printf x >> $backups/$first/kaihen/bin/extra
run "refuses a damaged backup" 'result 0 version 20261130 locked 0 error "The backup is damaged' restore $first
back_to newer2
mv $backups/$first/kaihen/bin/hen/main hen-away
run "refuses an incomplete one" 'result 0 version 20261130 locked 0 error "The backup is damaged' restore $first
back_to newer2
cp $backups/$first/backup.json description
sed 's#kaihen/bin/extra"#kaihen/../../escaped"#' description > $backups/$first/backup.json
run "refuses a path outside the SD card in a backup" 'result 0' restore $first
[ ! -e escaped ] && [ ! -e sd/escaped ]
back_to newer2
# A power cut before the description was written.
mv $backups/$first/backup.json description
mkdir -p $backups/mine $backups/0099-kaiHEN-1/kaihen
echo mine > $backups/mine/file
run "does not list half a backup" 'count 2' backups
echo 1 > sd/kaihen/bin/extra2
run "makes the next one" 'made 20261219.1 error ""' backup
[ ! -e $backups/$first ] && [ ! -e $backups/0099-kaiHEN-1 ]
[ "$(cat $backups/mine/file)" = mine ]
echo "ok: removes half a backup, but nothing else"

for i in 1 2 3 4 5; do
    echo $i > sd/kaihen/bin/extra3
    ./test backup > /dev/null
done
run "keeps the newest three" 'count 3' backups
[ ! -e $backups/0002-kaiHEN-20261219.1 ]
oldest=$(./test backups | tail -2 | head -1 | sed 's/^\[\(.*\)\].*/\1/')
echo 6 > sd/kaihen/bin/extra3
run "restores the oldest" 'result 3 version 20261219.1 locked 1 error ""' restore "$oldest"
run "and keeps it as well" 'count 4' backups
[ -e "$backups/$oldest/backup.json" ]

# hbmenu: menu NAME writes a menu that calls itself so.
menu() {
    python3 - "$1" > sd/hbmenu.nro <<'EOF'
import struct, sys
name = sys.argv[1].encode()
code = b"\0" * 16 + b"NRO0" + struct.pack("<II", 0, 0x200) + b"\0" * (0x200 - 28)
head = b"ASET" + struct.pack("<I6Q", 0, 0x38, 4, 0x3c, 0x4000, 0, 0)
sys.stdout.buffer.write(code + head + b"icon" + name.ljust(0x4000, b"\0"))
EOF
}
cp -r sd sd-before
rm -rf $backups
new_menu=check/sdcard/hbmenu.nro
menu nx-hbmenu
cp sd/hbmenu.nro old-menu
./test backup > /dev/null
with_menu=$(./test backups | sed -n '1s/^\[\(.*\)\].*/\1/p')
cmp old-menu "$backups/$with_menu/hbmenu.nro"
echo "ok: backs hbmenu up"
cp -r "$backups/$with_menu" with-menu
run "replaces hbmenu" 'error ""' install $server_url kaiHEN-20261208.1.zip
case "$result" in *"other menu"*) echo "FAILED: takes hbmenu for another menu"; exit 1 ;; esac
cmp $new_menu sd/hbmenu.nro
run "restores kaiHEN with its hbmenu" 'locked 1 error ""' restore "$with_menu"
cmp old-menu sd/hbmenu.nro
menu sphaira
cp sd/hbmenu.nro other-menu
run "leaves another menu alone" 'result 3 version 20261208.1 locked 1 error "" other menu' \
    install $server_url kaiHEN-20261208.1.zip
cmp other-menu sd/hbmenu.nro
run "also when it restores a backup" 'locked 1 error "" other menu' restore "$with_menu"
cmp other-menu sd/hbmenu.nro
# Sphaira puts hbmenu aside.
[ ! -e sd/switch/hbmenu.nro ]
mkdir -p sd/switch
cp old-menu sd/switch/hbmenu.nro
run "updates the hbmenu that is put aside" 'locked 1 error "" other menu' \
    install $server_url kaiHEN-20261208.1.zip
cmp other-menu sd/hbmenu.nro
cmp $new_menu sd/switch/hbmenu.nro
[ -z "$(find $backups -path '*switch*')" ]
cp other-menu sd/switch/hbmenu.nro
run "but nothing else in its place" 'locked 1 error "" other menu' \
    install $server_url kaiHEN-20261208.1.zip
cmp other-menu sd/hbmenu.nro
cmp other-menu sd/switch/hbmenu.nro
rm sd/switch/hbmenu.nro
# The user went back to hbmenu after this backup.
cp -r sd sd-menu
./test backup > /dev/null
with_other=$(./test backups | sed -n '1s/^\[\(.*\)\].*/\1/p')
cmp other-menu "$backups/$with_other/hbmenu.nro"
cp old-menu sd/hbmenu.nro
run "does not bring another menu back with a backup" 'locked 1 error ""' restore "$with_other"
cmp old-menu sd/hbmenu.nro
rm sd/hbmenu.nro
run "but does when there is none" 'locked 1 error ""' restore "$with_other"
cmp other-menu sd/hbmenu.nro
rm -rf sd
mv sd-menu sd
rm sd/hbmenu.nro
run "installs hbmenu when there is none" 'error ""' install $server_url kaiHEN-20261208.1.zip
cmp $new_menu sd/hbmenu.nro
# A backup of 2.6.0 or older has no menu. The installations above have deleted this one.
[ ! -e "$backups/$with_menu" ]
mv with-menu "$backups/$with_menu"
python3 - "$backups/$with_menu" <<'EOF'
import json, os, sys
path = sys.argv[1] + "/backup.json"
with open(path) as f: backup = json.load(f)
backup["files"] = [f for f in backup["files"] if f["name"] != "hbmenu.nro"]
with open(path, "w") as f: json.dump(backup, f)
os.remove(sys.argv[1] + "/hbmenu.nro")
EOF
run "restores a backup without a menu" 'locked 1 error ""' restore "$with_menu"
cmp $new_menu sd/hbmenu.nro
echo "ok: and keeps the menu then"
rm -rf sd
mv sd-before sd

# Deleting one by hand.
# deletes NAME RESULT FOLDER
deletes() {
    result=$(./test delete "$3")
    [ "$result" = "$2" ] || { echo "FAILED: $1: $result"; exit 1; }
    echo "ok: $1"
}
mkdir -p $backups/0098-kaiHEN-1/kaihen
gone=$(./test backups | sed -n '3s/^\[\(.*\)\].*/\1/p')
./test backups | grep -v "^\[$gone\]\|^count" > backups-left
cp -r sd/kaihen before-delete
deletes "deletes a backup" deleted "$gone"
[ ! -e "$backups/$gone" ]
./test backups | grep -v '^count' | cmp - backups-left
run "and only that one" 'count 3' backups
back_to before-delete
deletes "does not mind when it is gone already" deleted "$gone"
for name in '' . .. mine README.txt ../backups "$oldest/../mine" "$oldest/kaihen" "/$oldest"; do
    deletes "does not delete \"$name\"" "not deleted" "$name"
done
[ "$(cat $backups/mine/file)" = mine ]
[ -e $backups/README.txt ]
deletes "deletes what is left of one" deleted 0098-kaiHEN-1
[ ! -e $backups/0098-kaiHEN-1 ]
# Not for root, who may delete anything.
if [ "$(id -u)" != 0 ]; then
    chmod 555 "$backups/$oldest"
    deletes "says when it cannot delete one" "not deleted" "$oldest"
    chmod 755 "$backups/$oldest"
    run "and keeps it whole then" 'count 3' backups
    [ -e "$backups/$oldest/kaihen/bin/hen/main" ]
fi

# The backup cannot be written: nothing may change.
echo 7 > sd/kaihen/bin/extra3
mv $backups backups-away
echo "a file" > $backups
cp -r sd/kaihen before-full
run "installs nothing without a backup" 'so nothing was changed' install $server_url kaiHEN-20261208.1.zip
back_to before-full
mv $backups not-a-folder
mv backups-away $backups

# A file where a folder is needed stops the restoration halfway.
newest=$(./test backups | head -1 | sed 's/^\[\(.*\)\].*/\1/')
mv sd/kaihen/lib lib-away
echo file > sd/kaihen/lib
cp -r sd/kaihen before-half
run "puts everything back after a failure" 'The old ones were put back' restore "$newest"
back_to before-half
mv sd/kaihen/bin/hen/main hen-away
run "needs a kaiHEN to back up" 'failed 20261219.1 error "The SD card has no kaiHEN."' backup

# The updates of this app itself.
app=sd/switch/kaihen-manager.nro
# make_app VERSION FILE: as elf2nro makes it, with the parts that count.
make_app() {
    python3 - "$1" "$2" <<'EOF'
import struct, sys
code = b"\0" * 16 + b"NRO0" + struct.pack("<II", 0, 0x200) + b"\0" * (0x200 - 28)
nacp = bytearray(0x4000)
nacp[0x3060:0x3060 + len(sys.argv[1])] = sys.argv[1].encode()
head = b"ASET" + struct.pack("<I6Q", 0, 0x38, 4, 0x3c, 0x4000, 0, 0)
open(sys.argv[2], "wb").write(code + head + b"icon" + nacp)
EOF
}
# publish_app TAG [VERSION]: the latest release.
publish_app() {
    rm -rf release/test/manager
    mkdir -p release/test/manager
    make_app "${2-$1}" "release/test/manager/$1.nro"
}
# manager NAME TEXT [ARGV0]
manager() {
    run "$1" "$2" manager $server_url "${3-$app}"
    [ ! -e "$app.new" ] && [ ! -e sd/switch/kaihen-manager-old.nro ] ||
        { echo "FAILED: $1: files left over"; exit 1; }
}
same_app() {
    [ "$(cat $app)" = mine ] || { echo "FAILED: this app changed"; exit 1; }
}
cp -r sd/kaihen kaihen-before
echo mine > $app
rm -rf release/test
manager "says that this app has no release" 'result 0 version 1.3.0 to  at sd/switch/kaihen-manager.nro locked 0 error "test/manager has no releases'
publish_app 1.3.0
manager "does not replace this app by the same version" 'result 1 version 1.3.0 to 1.3.0'
publish_app 1.2.9
manager "nor by an older one" 'result 1 version 1.3.0 to 1.2.9'
same_app
publish_app 1.10.0
manager "updates this app" 'result 3 version 1.3.0 to 1.10.0 at sd/switch/kaihen-manager.nro locked 1 error ""'
cmp release/test/manager/1.10.0.nro $app
echo 'New: `notes`' > release/test/manager/1.10.0.notes
result=$(./test notes $server_url app | tail -2 | tr '\n' '|')
check "reads the notes of this app's release" 'New: notes|bytes 10|'
echo mine > $app
publish_app v1.3.1 1.3.1
manager "also with a v before the version" 'result 3 version 1.3.0 to 1.3.1'
echo mine > $app
mkdir -p "sd/switch/my apps"
echo mine > "sd/switch/my apps/manager.nro"
manager "replaces the file that is open" 'at sd/switch/my apps/manager.nro locked 1 error ""' "sd/switch/my apps/manager.nro"
cmp release/test/manager/v1.3.1.nro "sd/switch/my apps/manager.nro"
[ "$(ls "sd/switch/my apps")" = manager.nro ]
same_app
manager "uses the usual place when that is not known" 'at sd/switch/kaihen-manager.nro locked 1' ''
echo mine > $app
manager "and never one outside the SD card" 'at sd/switch/kaihen-manager.nro locked 1' sd/../test
echo mine > $app
touch release/test/manager/v1.3.1.bad
manager "refuses a damaged download of this app" 'result 0 version 1.3.0 to 1.3.1 at sd/switch/kaihen-manager.nro locked 0 error "The downloaded file is damaged'
same_app
publish_app 1.4.0 1.3.9
manager "refuses a file with another version" 'locked 0 error "The downloaded file is not KaiHEN Manager 1.4.0'
same_app
echo "no app at all, but long enough to be read as one" > release/test/manager/1.4.0.nro
manager "refuses a file that is no app" 'locked 0 error "The downloaded file is not KaiHEN Manager 1.4.0'
same_app
publish_app 1.4
manager "refuses a version that it cannot compare" 'result 0 version 1.3.0 to  at'
same_app
publish_app 1.4.0
# What the menu says is kept for some hours: GitHub answers only 60 questions per hour.
kept=sd/config/kaihen-manager/latest.json
# recall NAME TEXT [SERVER] [SOURCE]
recall() {
    run "$1" "$2" recall "${3-http://127.0.0.1:1}" "${4-SeanHeuc/kaihen}"
}
# kept_since SECONDS: how long ago the answers came.
kept_since() {
    python3 - $kept "$1" <<'EOF'
import json, sys, time
kept = json.load(open(sys.argv[1]))
for answer in kept["answers"]: answer["time"] = int(time.time()) - int(sys.argv[2])
json.dump(kept, open(sys.argv[1], "w"))
EOF
}
rm -f $kept
cp sd/kaihen/system.json system-before
echo '{"version": "20261208.1"}' > sd/kaihen/system.json
recall "keeps nothing without an answer" 'kaiHEN asked "" -1 | app asked "" 0'
[ ! -e $kept ]
recall "asks about kaiHEN and this app" 'kaiHEN asked "20261219.1" 2 | app asked "1.4.0" 1' $server_url
recall "and not again soon" 'kaiHEN known "20261219.1" 2 | app known "1.4.0" 1'
echo '{"version": "20261219.1"}' > sd/kaihen/system.json
recall "but sees that kaiHEN was updated" 'kaiHEN known "20261219.1" 1 | app known "1.4.0" 1'
echo '{"version": "20261208.1"}' > sd/kaihen/system.json
recall "asks about another source" 'kaiHEN asked "20261227.chlorine" 2 | app known "1.4.0" 1' $server_url Ben216k/kaihen
recall "and still knows the first one" 'kaiHEN known "20261219.1" 2 | app known "1.4.0" 1'
kept_since 28000
recall "knows them for almost 8 hours" 'kaiHEN known "20261219.1" 2 | app known "1.4.0" 1'
kept_since 28801
recall "but no longer" 'kaiHEN asked "" -1 | app asked "" 0'
kept_since -600
recall "nor when the clock was wrong" 'kaiHEN asked "" -1 | app asked "" 0'
echo '{"answers": [1, {}, {"time": "x"}, ' > $kept
recall "nor from a damaged file" 'kaiHEN asked "" -1 | app asked "" 0'
echo '{"answers": [1, {}, {"time": "x"}, null]}' > $kept
recall "nor from another one" 'kaiHEN asked "20261219.1" 2 | app asked "1.4.0" 1' $server_url
recall "which it replaces" 'kaiHEN known "20261219.1" 2 | app known "1.4.0" 1'
# The user does not want this version of the app: the start does not ask about it again.
run "wants each version at first" wanted declined 1.4.0
./test decline 1.4.0
run "remembers the version that was declined" declined declined 1.4.0
run "but not for the next one" wanted declined 1.4.1
recall "and still knows the answers" 'kaiHEN known "20261219.1" 2 | app known "1.4.0" 1'
kept_since 28801
recall "asks again after 8 hours" 'kaiHEN asked "20261219.1" 2 | app asked "1.4.0" 1' $server_url
run "but not the user" declined declined 1.4.0
./test decline 1.4.1
run "only remembers the last one" wanted declined 1.4.0
rm $kept
mv system-before sd/kaihen/system.json
mkdir -p sd/switch/kaihen-manager-old.nro/full
run "keeps this app when it cannot be replaced" 'locked 1 error "The file could not be replaced' manager $server_url $app
same_app
[ ! -e $app.new ]
mv sd/switch/kaihen-manager-old.nro old-folder
mv $app away.nro
run "needs this app's file" 'no file' manager $server_url ''
diff -r kaihen-before sd/kaihen
echo "ok: changes nothing of kaiHEN"

# Plugins. Which kaiHEN is installed shows in the texts of whatever starts it.
plugins=sd/kaihen/plugins
mv "$plugins" plugins-before
mkdir -p "$plugins"
# kaihen_with TEXT...: installs one with these texts.
kaihen_with() {
    { printf 'MOD0\000\001/kaihen/plugins\000fla'; printf '%s\000' "$@"; printf 'end'; } \
        > sd/kaihen/bin/bootstrap.bin
}
flag_kaihen() {
    kaihen_with "not started: flags/manual.flag (started by hand only)" "added to games: attach in toolbox.json"
}
toolbox_kaihen() { kaihen_with "not started: auto_start is false in its toolbox.json"; }
old_kaihen() { kaihen_with /kaihen/plugins/ .nso @Sdcard:/kaihen/plugin-packages/; }
# add NAME: a plugin in its folder.
add() {
    mkdir -p "$plugins/$1"
    echo "program of $1" > "$plugins/$1/$1.nso"
}
# Only zebra in its folder and loose beside it.
two_plugins() {
    [ ! -e plugins-old ] || rm -r plugins-old
    mv "$plugins" plugins-old
    mkdir -p "$plugins"
    add zebra
    echo loose > "$plugins/loose.nso"
}
# plugins_are NAME TEXT, with | between the lines.
plugins_are() {
    result=$(./test plugins | tr '\n' '|')
    [ "$result" = "$2|" ] || { echo "FAILED: $1: $result"; exit 1; }
    echo "ok: $1"
}
# plugin NAME RESULT PLUGIN on|off|delete
plugin() {
    result=$(./test plugin "$3" "$4")
    case "$result" in "$2"*) echo "ok: $1" ;; *) echo "FAILED: $1: $result"; exit 1 ;; esac
}
# plugin_files_are NAME FILES
plugin_files_are() {
    result=$(cd "$plugins" && find . -type f | sort | xargs echo)
    [ "$result" = "$2" ] || { echo "FAILED: $1: $result"; exit 1; }
    echo "ok: $1"
}
# toolbox_is NAME TEXT: what Python reads in zebra's.
toolbox_is() {
    result=$(python3 -c 'import json, sys; print(json.load(open(sys.argv[1])))' "$plugins/zebra/toolbox.json")
    [ "$result" = "$2" ] || { echo "FAILED: $1: $result"; exit 1; }
    echo "ok: $1"
}

flag_kaihen
plugins_are "finds no plugins" 'count 0'
mv "$plugins" no-plugins
plugins_are "nor without their folder" 'count 0'
mv no-plugins "$plugins"
add zebra
add Apple
echo loose > "$plugins/loose.nso"
echo loose > "$plugins/apple.NSO"
echo '{"attach": true}' > "$plugins/Apple/toolbox.json"
mkdir -p "$plugins/empty" "$plugins/layeredfs" "$plugins/__MACOSX" "$plugins/.hidden"
echo x | tee "$plugins/layeredfs.nso" "$plugins/._zebra.nso" "$plugins/readme.txt" "$plugins/.nso" > /dev/null
long=$(printf 'n%.0s' $(seq 63))
echo x | tee "$plugins/$long.nso" "$plugins/n$long.nso" > /dev/null
plugins_are "lists plugins in folders and beside them once, by name" \
    "[Apple] on games fixed|[empty] off incomplete fixed EMPTY|[loose] on|[$long] on|[zebra] on|count 5"

two_plugins
add off
add late
add broken
cat > sd/kaihen/plugin-status.txt <<'EOF'
zebra: running; HEN lists its service
loose: not started: its .nso could not be moved into its folder (stage 3, result 0x202)
other: running
off: not started: flags/manual.flag (started by hand only)
broken: not started: <name>.nso is incomplete or not an NSO
late: failed to start; the plugins after it were not started
zeb: running
EOF
plugins_are "reads what kaiHEN wrote about them" \
    '[broken] on problem: broken.nso is incomplete or not an NSO|[late] on problem: failed to start; the plugins after it were not started|[loose] on problem: its .nso could not be moved into its folder (stage 3, result 0x202)|[off] on|[zebra] on|count 5'
rm sd/kaihen/plugin-status.txt

# A kaiHEN that looks for flags/manual.flag.
two_plugins
plugin "keeps a plugin from starting" done zebra off
plugin "also one that is not in a folder yet" done loose off
plugins_are "shows that" '[loose] off|[zebra] off|count 2'
plugin_files_are "does it with a file of its own" \
    './loose.nso ./loose/flags/manual.flag ./zebra/flags/manual.flag ./zebra/zebra.nso'
plugin "lets it start again" done zebra on
plugin "and the other one" done loose on
plugin "does not mind when it does already" done loose on
plugin_files_are "leaves nothing behind" './loose.nso ./zebra/zebra.nso'
[ "$(ls "$plugins" | xargs echo) $(ls "$plugins/zebra")" = "loose.nso zebra zebra.nso" ]
echo '{"auto_start": false}' > "$plugins/zebra/toolbox.json"
plugins_are "ignores toolbox.json when kaiHEN does" '[loose] on|[zebra] on|count 2'
mkdir -p "$plugins/zebra/flags/manual.flag"
plugins_are "and a folder with the flag's name" '[loose] on|[zebra] on|count 2'

# One that looks in toolbox.json.
two_plugins
toolbox_kaihen
plugin "keeps a plugin from starting with toolbox.json" done zebra off
toolbox_is "by writing that into it" "{'auto_start': False}"
plugins_are "shows that too" '[loose] on|[zebra] off|count 2'
flag_kaihen
plugins_are "and it still counts after an update of kaiHEN" '[loose] on|[zebra] off|count 2'
toolbox_kaihen
plugin "lets it start again too" done zebra on
plugin_files_are "leaves no toolbox.json behind that was not there" './loose.nso ./zebra/zebra.nso'
printf '\357\273\277{"load_priority": 7, "url": "a/b", "auto_start": true, "more": {"auto_start": false}}\r\n' > "$plugins/zebra/toolbox.json"
plugins_are "reads a file from Windows" '[loose] on|[zebra] on|count 2'
plugin "turns off a plugin that has a toolbox.json" done zebra off
grep -q '"a/b"' "$plugins/zebra/toolbox.json"
toolbox_is "changes only one thing in it" "{'load_priority': 7, 'url': 'a/b', 'auto_start': False, 'more': {'auto_start': False}}"
plugin "and turns it on" done zebra on
toolbox_is "with the rest still there" "{'load_priority': 7, 'url': 'a/b', 'more': {'auto_start': False}}"
for text in '{"auto_start": false' '{"auto_start": false} x' '["auto_start"]' '{"auto_start": false,}' \
    "{\"auto_start\": false, \"x\": \"$(printf '%01000d' 0)\"}" ''; do
    printf '%s' "$text" > "$plugins/zebra/toolbox.json"
    cp "$plugins/zebra/toolbox.json" toolbox.before
    result=$(./test plugins | tail -2 | head -1)
    [ "$result" = '[zebra] on' ] || { echo "FAILED: toolbox.json $text: $result"; exit 1; }
    result=$(./test plugin zebra off)
    case "$result" in "not done: The file toolbox.json"*) ;; *) echo "FAILED: $text: $result"; exit 1 ;; esac
    cmp toolbox.before "$plugins/zebra/toolbox.json"
    [ ! -e "$plugins/zebra/flags" ]
done
echo "ok: leaves a toolbox.json alone that kaiHEN ignores"
for text in '{"auto_start": 0}' '{"auto_start": "false"}' '{"auto_start": null}'; do
    echo "$text" > "$plugins/zebra/toolbox.json"
    result=$(./test plugins | tail -2 | head -1)
    [ "$result" = '[zebra] on' ] || { echo "FAILED: toolbox.json $text: $result"; exit 1; }
done
echo "ok: only takes false for off, as kaiHEN does"
printf '{"x": "%01000d"}' 0 > "$plugins/zebra/toolbox.json"
plugin "does not make toolbox.json too large for kaiHEN" "not done: The file toolbox.json" zebra off
printf '{"x": "%0993d"}' 0 > "$plugins/zebra/toolbox.json"
plugin "but uses what room there is" done zebra off
[ "$(wc -c < "$plugins/zebra/toolbox.json")" -le 1024 ]
plugins_are "so that it counts" '[loose] on|[zebra] off|count 2'

# An older one, which starts every file beside the folders.
two_plugins
old_kaihen
mkdir -p "$plugins/data"
plugins_are "knows what an older kaiHEN starts" '[loose] on|[zebra] off fixed|count 2'
plugin "keeps a plugin from starting with an older kaiHEN" done loose off
plugin_files_are "by moving it into a folder" \
    './loose/flags/manual.flag ./loose/loose.nso ./zebra/zebra.nso'
plugins_are "shows that as well" '[loose] off fixed|[zebra] off fixed|count 2'
flag_kaihen
plugins_are "which a newer kaiHEN understands" '[data] off incomplete fixed EMPTY|[loose] off|[zebra] on|count 3'
old_kaihen
plugin "lets it start again with an older kaiHEN" done loose on
plugin_files_are "by moving it back" './loose.nso ./zebra/zebra.nso'
[ ! -e "$plugins/loose" ]
[ "$(cat "$plugins/loose.nso")" = loose ]
echo newer > "$plugins/zebra.nso"
plugin "takes the newer one of two files" done zebra off
[ "$(cat "$plugins/zebra/zebra.nso")" = newer ]
[ ! -e "$plugins/zebra.nso" ]
plugin "also on the way back" done zebra on
[ "$(cat "$plugins/zebra.nso")" = newer ]
[ ! -e "$plugins/zebra" ]

two_plugins
rm sd/kaihen/bin/bootstrap.bin
printf '@Sdcard:/kaihen/plugin-packages/' > sd/kaihen/bootstrap.bin
plugins_are "looks in the other place for it" '[loose] on|[zebra] off fixed|count 2'
printf '@Sdcard:/kaihen/plugin-package' > sd/kaihen/bootstrap.bin
plugins_are "expects an unknown kaiHEN to be a new one" '[loose] on|[zebra] on|count 2'
rm sd/kaihen/bootstrap.bin
plugins_are "also when there is none" '[loose] on|[zebra] on|count 2'
flag_kaihen

# Deleting.
add folder
mkdir -p "$plugins/zebra/data/deep" sd/kaihen/plugin-packages
echo x > "$plugins/zebra/data/deep/file"
echo x | tee sd/kaihen/plugin-packages/zebra.nsp sd/kaihen/plugin-packages/loose.nsp > /dev/null
for name in '' . .. ../plugins folder/folder.nso /folder 'folder\' folder/ "n$long"; do
    plugin "does not delete the plugin \"$(printf '%.20s' "$name")\"" "not done" "$name" delete
done
plugin_files_are "and deleted nothing" \
    './folder/folder.nso ./loose.nso ./zebra/data/deep/file ./zebra/zebra.nso'
plugin "deletes a plugin" done zebra delete
plugin_files_are "with all that is in its folder, and nothing else" './folder/folder.nso ./loose.nso'
[ "$(ls sd/kaihen/plugin-packages) $(ls "$plugins" | xargs echo)" = "loose.nsp folder loose.nso" ]
plugin "does not mind when it is gone" done zebra delete
if [ "$(id -u)" != 0 ]; then
    chmod 555 "$plugins/folder"
    plugin "says when a plugin cannot be deleted" "not done" folder delete
    plugin "or not changed" "not done: The SD card" folder off
    chmod 755 "$plugins/folder"
    plugins_are "and it is as before then" '[folder] on|[loose] on|count 2'
fi
# The versions in the plugins' files.
two_plugins
flag_kaihen
# version_is NAME VERSION packed|plain MARK TEXT [CUT]: see nso.py. - is no version.
version_is() {
    says=" version $2"
    [ "$2" != - ] || says=
    name=$1
    shift 2
    python3 "$here/tests/nso.py" "$plugins/zebra/zebra.nso" "$@"
    plugins_are "$name" "[loose] on|[zebra] on$says|count 2"
}
version_is "reads a plugin's version" 2.1.0 packed 2.1.0 ''
version_is "also from a file that is not packed" 2.1.0 plain 2.1.0 ''
version_is "shows it without a v" 1.4.0-beta.2+5 packed v1.4.0-beta.2+5 ''
version_is "prefers it to one in a text" 2.1.0 packed 2.1.0 'zebra v1.0.0'
version_is "finds one in a text" 1.0.2 packed '' 'This is zebra v1.0.2.'
version_is "also without a v, and in a file that is not packed" 1.0.2 plain '' 'zebra 1.0.2 (test)'
version_is "goes on after a text without one" 0.3 packed '' 'zebra 2 failed, zebra v, zebra , zebra 0.3'
version_is "shows none when there is none" - packed '' 'zebra started 1.0.2'
version_is "nor another plugin's" - packed '' 'my-zebra 1.0.2, zebras 1.0.2, zebra-app 1.0.2'
version_is "nor what is no version" - packed 'a b' 'zebra 5, zebra version 1.0'
version_is "nor one that is too long" - packed 1.000000000000000000000000000000000 ''
version_is "reads what there is of a damaged file" 2.1.0 packed 2.1.0 'zebra v1.0.0' 60
version_is "shows none when that is not enough" - packed 2.1.0 'zebra v1.0.0' 20
version_is "nor from an empty one" - packed 2.1.0 '' 0
python3 "$here/tests/nso.py" "$plugins/loose.nso" plain '' 'loose 3.1'
echo NSO0 > "$plugins/zebra/zebra.nso"
plugins_are "reads one that is not in a folder, and minds no short file" \
    '[loose] on version 3.1|[zebra] on|count 2'
python3 "$here/tests/nso.py" "$plugins/zebra/zebra.nso" packed 1.0.9 ''
python3 "$here/tests/nso.py" newer.nso packed 1.0.10 ''
result=$(./test plugins newer.nso | tr '\n' '|')
[ "$result" = '[loose] on version 3.1|[zebra] on version 1.0.10|count 2|' ] || { echo "FAILED: $result"; exit 1; }
echo "ok: reads it again from a new file"

# Ultrahand.
two_plugins
flag_kaihen
rm -rf sd/switch/.overlays sd/config/ultrahand
uh=release/ppkantorski/Ultrahand-Overlay
menu=sd/switch/.overlays/ovlmenu.ovl
loader=$plugins/nx-ovlloader/nx-ovlloader.nso
mkdir -p $uh
# publish TAG [OPTION...]: a release for Switch 2. See ultrahand.py.
publish() {
    tag=$1
    shift
    python3 "$here/tests/ultrahand.py" "$uh/$tag.sdout-ounce.zip" "${tag#v}" "$@"
}
# ultrahand NAME TEXT [install]
ultrahand() {
    name=$1 text=$2
    shift 2
    run "$name" "$text" known nx-ovlloader $server_url "$@"
}
nothing_new() {
    [ ! -e sd/switch/.overlays ] && [ ! -e sd/config/ultrahand ] && [ ! -e "$plugins/nx-ovlloader" ] ||
        { echo "FAILED: something was installed"; exit 1; }
}
ultrahand "says that Ultrahand has no release" 'none  result 0 version  numbered'
echo zip > $uh/v2.6.5.sdout.zip
ultrahand "does not take the files for Switch 1" 'error "No release of ppkantorski/Ultrahand-Overlay has files for Switch 2'
publish v2.7.0
touch $uh/v2.7.0.pre
touch -t 202601010000 $uh/v2.7.0.sdout-ounce.zip
ultrahand "takes a prerelease when no other has files for Switch 2" 'none  result 2 version 2.7.0 pre'
publish v2.6.9
touch -t 202512010000 $uh/v2.6.9.sdout-ounce.zip
ultrahand "but rather one that is none" 'none  result 2 version 2.6.9 numbered'
publish v2.6.10
touch -t 202512020000 $uh/v2.6.10.sdout-ounce.zip
ultrahand "and the newest of these" 'none  result 2 version 2.6.10 numbered'
echo '{"version": "20261227.chlorine"}' > sd/kaihen/system.json
ultrahand "knows a kaiHEN with a date for a version" 'version 2.6.10 numbered 0'
echo '{"version": "1.0.0"}' > sd/kaihen/system.json
ultrahand "and one with a number" 'version 2.6.10 numbered 1'
nothing_new

rm $uh/v2.7.0.* $uh/v2.6.9.*
touch $uh/v2.6.10.sdout-ounce.bad
ultrahand "refuses a damaged download of Ultrahand" 'result 0 version 2.6.10 numbered 1 now none  locked 0 error "The downloaded file is damaged' install
rm $uh/v2.6.10.sdout-ounce.bad
for file in kaihen/bin/hen/main ../outside switch/kaihen-manager.nro atmosphere/hosts/x; do
    publish v2.6.10 $file
    ultrahand "refuses a zip with $file" 'locked 0 error "The release could not be unpacked' install
done
publish v2.6.10 switch1
ultrahand "refuses the menu for Switch 1" 'locked 0 error "The zip is not Ultrahand for Switch 2' install
publish v2.6.10 without=kaihen/plugins/nx-ovlloader/nx-ovlloader.nso
ultrahand "refuses a zip without the plugin" 'locked 0 error "The zip is not Ultrahand for Switch 2' install
nothing_new
[ ! -e outside ] && [ ! -e sd/atmosphere ]

publish v2.6.10 README.md
cp -r sd/kaihen kaihen-before-ultrahand
ultrahand "installs Ultrahand" 'none  result 3 version 2.6.10 numbered 1 now has 2.6.10 locked 1 error ""' install
result=$(cd sd && find switch/.overlays switch/.packages switch/Ultrahand-Reload config/ultrahand | sort | xargs echo)
[ "$result" = "config/ultrahand config/ultrahand/.sounds config/ultrahand/.sounds/default.zip config/ultrahand/assets config/ultrahand/assets/notifications config/ultrahand/assets/ppkantorski-1.rgba config/ultrahand/downloads config/ultrahand/flags config/ultrahand/flags/NTP_SYNC_PENDING.flag config/ultrahand/flags/notifications config/ultrahand/lang config/ultrahand/lang/en.json config/ultrahand/notifications config/ultrahand/sounds config/ultrahand/sounds/move.wav config/ultrahand/sounds/on.wav config/ultrahand/themes config/ultrahand/themes/ultra.ini config/ultrahand/wallpapers config/ultrahand/wallpapers/atmosphere.rgba switch/.overlays switch/.overlays/ovlmenu.ovl switch/.packages switch/Ultrahand-Reload switch/Ultrahand-Reload/Ultrahand-Reload.nro" ] ||
    { echo "FAILED: $result"; exit 1; }
[ ! -e sd/README.md ]
echo "ok: with all its files and folders"
plugins_are "and its plugin, which starts with kaiHEN" '[loose] on|[nx-ovlloader] on|[zebra] on|count 3'
mv "$plugins/nx-ovlloader" installed-loader
diff -r kaihen-before-ultrahand sd/kaihen
mv installed-loader "$plugins/nx-ovlloader"
echo "ok: changes nothing else of kaiHEN"
ultrahand "is up to date then" 'has 2.6.10 result 1 version 2.6.10'
publish v2.6.9
touch -t 203001010000 $uh/v2.6.9.sdout-ounce.zip
ultrahand "does not offer an older version" 'has 2.6.10 result 1 version 2.6.9'
rm $uh/v2.6.9.* $uh/v2.6.10.*

# An update keeps what is the user's.
user_files="config/ultrahand/config.ini config/ultrahand/theme.ini switch/.packages/package.ini config/nx-ovlloader/heap_size.bin kaihen/plugins/nx-ovlloader/toolbox.json"
mkdir -p sd/config/nx-ovlloader
for file in $user_files; do echo mine > sd/$file; done
echo mine > sd/switch/.overlays/other.ovl
printf '[other]\ncurrent_sounds_x=default\n[ultrahand]\r\n current_sounds = chimes\r\nkey=1\n' > sd/config/ultrahand/config.ini
cp sd/config/ultrahand/config.ini config.before
echo mine | tee sd/config/ultrahand/sounds/on.wav sd/config/ultrahand/lang/en.json "$loader" > /dev/null
plugin "turns off its plugin" done nx-ovlloader off
publish v2.7.0 $user_files switch/.overlays/other.ovl
ultrahand "updates Ultrahand" 'has 2.6.10 result 3 version 2.7.0 numbered 1 now has 2.7.0 locked 1 error ""' install
for file in $user_files switch/.overlays/other.ovl; do
    [ $file = config/ultrahand/config.ini ] || [ "$(cat sd/$file)" = mine ] || { echo "FAILED: $file changed"; exit 1; }
done
cmp config.before sd/config/ultrahand/config.ini
[ "$(cat sd/config/ultrahand/sounds/on.wav)" = mine ]
echo "ok: keeps the user's settings, packages, sounds and overlays"
[ "$(cat sd/config/ultrahand/lang/en.json) $(cat "$loader")" = "new new" ]
echo "ok: and replaces its own files"
plugins_are "leaves its plugin off" '[loose] on|[nx-ovlloader] off|[zebra] on|count 3'
printf 'current_sounds=default' > sd/config/ultrahand/config.ini
publish v2.7.1
ultrahand "updates it again" 'now has 2.7.1' install
[ "$(cat sd/config/ultrahand/sounds/on.wav)" = new ]
echo "ok: replaces the usual sounds"

# Deleting it leaves what is the user's.
cp -r sd sd-with-ultrahand
echo mine > sd/switch/Ultrahand-Reload/mine
run "deletes Ultrahand" deleted known nx-ovlloader delete
[ ! -e $menu ] && [ ! -e "$plugins/nx-ovlloader" ] && [ ! -e sd/switch/Ultrahand-Reload/Ultrahand-Reload.nro ]
for file in switch/Ultrahand-Reload/mine switch/.packages/package.ini switch/.overlays/other.ovl config/ultrahand/theme.ini config/nx-ovlloader/heap_size.bin; do
    [ "$(cat sd/$file)" = mine ] || { echo "FAILED: $file is gone"; exit 1; }
done
plugins_are "and no other plugin" '[loose] on|[zebra] on|count 2'
rm -rf sd
cp -r sd-with-ultrahand sd
run "deletes it with its folder" deleted known nx-ovlloader delete
[ ! -e sd/switch/Ultrahand-Reload ]
rm -rf sd
mv sd-with-ultrahand sd

# The files that it began with come back when one cannot be replaced.
publish v2.7.2
echo mine > "$loader"
mv sd/switch/Ultrahand-Reload/Ultrahand-Reload.nro reload.nro
rmdir sd/switch/Ultrahand-Reload
echo "in the way" > sd/switch/Ultrahand-Reload
ultrahand "puts the old files back after a failure" 'has 2.7.1 result 0 version 2.7.2 numbered 1 now has 2.7.1 locked 1 error "The files could not be replaced' install
[ "$(cat "$loader") $(cat sd/switch/Ultrahand-Reload)" = "mine in the way" ]
rm sd/switch/Ultrahand-Reload

# With an older kaiHEN the plugin must be beside the folders.
python3 "$here/tests/ultrahand.py" menu.zip 2.7.1 switch1
unzip -q -o menu.zip switch/.overlays/ovlmenu.ovl -d sd
ultrahand "does not count the menu for Switch 1" 'none  result 2 version 2.7.2'
plugin "deletes its plugin" done nx-ovlloader delete
rm $menu
old_kaihen
ultrahand "installs it with an older kaiHEN" 'none  result 3 version 2.7.2 numbered 1 now has 2.7.2' install
plugins_are "where that one starts it" '[loose] on|[nx-ovlloader] on|[zebra] off fixed|count 3'
[ -f "$plugins/nx-ovlloader.nso" ] && [ ! -e "$plugins/nx-ovlloader" ]
flag_kaihen
publish v2.7.3
ultrahand "updates it there" 'now has 2.7.3' install
[ -f "$plugins/nx-ovlloader.nso" ] && [ ! -e "$plugins/nx-ovlloader" ]
plugin "deletes its plugin there" done nx-ovlloader delete
ultrahand "misses its plugin" 'none  result 2 version 2.7.3'

# Sphaira, which is an app and no plugin.
sp=release/NaGaa95/sphaira
app=sd/switch/sphaira/sphaira.nro
video=sd/config/sphaira/plugins/video.plugin
mkdir -p $sp
cp -r sd sd-before
make_sphaira() { python3 "$here/tests/sphaira.py" "$@"; }
# sphaira NAME TEXT [install]
sphaira() {
    name=$1 text=$2
    shift 2
    run "$name" "$text" known switch/sphaira $server_url "$@"
}
no_sphaira() {
    [ ! -e sd/switch/sphaira ] && [ ! -e sd/config/sphaira ] ||
        { echo "FAILED: something of Sphaira was installed"; exit 1; }
}
make_sphaira zip $sp/1.1.7.sphaira.zip 1.1.7
sphaira "finds Sphaira" 'none  result 2 version 1.1.7 numbered 1 now none'
touch $sp/1.1.7.sphaira.bad
sphaira "refuses a damaged download of it" 'now none  locked 0 error "The downloaded file is damaged' install
rm $sp/1.1.7.sphaira.bad
make_sphaira zip $sp/1.1.7.sphaira.zip 1.1.7 without=nx2/switch/sphaira/sphaira.nro
sphaira "refuses a release for Switch 1 alone" 'locked 0 error "The zip has no Sphaira for Switch 2' install
make_sphaira zip $sp/1.1.7.sphaira.zip 1.1.7 swapped
sphaira "and the wrong program in the right place" 'locked 0 error "The zip has no Sphaira for Switch 2' install
no_sphaira
make_sphaira zip $sp/1.1.7.sphaira.zip 1.1.7
cp sd/hbmenu.nro menu-before
sphaira "installs it" 'none  result 3 version 1.1.7 numbered 1 now has 1.1.7 locked 1 error ""' install
unzip -p $sp/1.1.7.sphaira.zip nx2/switch/sphaira/sphaira.nro | cmp - $app
[ "$(cat $video)" = "video 1.1.7" ] && [ ! -e sd/nx2 ] && [ ! -e sd/kaihen/kaihen-manager ]
cmp menu-before sd/hbmenu.nro
echo "ok: the one for Switch 2, and leaves hbmenu alone"
run "knows which file to open" 'sd/switch/sphaira/sphaira.nro there' known switch/sphaira program
run "says what it is" 'A homebrew menu with a file manager |  | The app. Your settings' known switch/sphaira texts
sphaira "is up to date" 'has 1.1.7 result 1 version 1.1.7'
echo mine > sd/config/sphaira/config.ini
echo mine > sd/switch/sphaira/mine
rm $sp/1.1.7.sphaira.zip
make_sphaira zip $sp/1.1.10.sphaira.zip 1.1.10 without=config/sphaira/plugins/video.plugin
sphaira "updates it, also without the video plugin" 'has 1.1.7 result 3 version 1.1.10 numbered 1 now has 1.1.10' install
[ "$(cat sd/config/sphaira/config.ini) $(cat $video)" = "mine video 1.1.7" ]
make_sphaira zip $sp/1.0.9.sphaira.zip 1.0.9
touch -t 202612010900 $sp/1.0.9.sphaira.zip
sphaira "lists no version from before the one for Switch 2" 'versions 1 [1.1.10 latest installed] error ""' versions
rm $sp/1.0.9.sphaira.zip
make_sphaira app $app sphaira 1.2.0 2
sphaira "does not go back to an older one" 'has 1.2.0 result 1 version 1.1.10'
for console in 0 1; do
    make_sphaira app $app sphaira 1.2.0 $console
    sphaira "does not count the one for Switch 1 ($console)" 'none  result 2 version 1.1.10'
done
sphaira "and replaces it" 'none  result 3 version 1.1.10 numbered 1 now has 1.1.10' install

# As the homebrew menu.
settings=sd/config/sphaira/config.ini
rm -rf sd/config/sphaira
make_sphaira app sd/hbmenu.nro nx-hbmenu 3.6.1 0
cp sd/hbmenu.nro menu-before
cp $app app-before
run "is not the menu yet" 'other locked 0 error ""' menu which
details() {
    run "$1" "$2" known "$3" details
}
details "shows where it is" 'About: A homebrew menu with a file manager, by ITotalJustice and NaGaa95~Version: 1.1.10~Installed at: /switch/sphaira/sphaira.nro~[Release notes: And a QR code for its GitHub page] notes~[Choose a version: Also an older one] versions~[Homebrew menu: Open Sphaira in place of hbmenu, off] menu~' switch/sphaira
run "becomes the menu" 'changed sphaira locked 1 error ""' menu on
cmp $app sd/hbmenu.nro
cmp menu-before sd/switch/hbmenu.nro
[ ! -e sd/kaihen/kaihen-manager ]
[ ! -e sd/config/sphaira ]
echo "ok: and makes no settings for it"
mkdir -p sd/config/sphaira/themes
echo mine > $settings
run "knows that it was opened" 'sphaira opened locked 0' menu which
details "shows that it is the menu" 'Version: 1.1.10~Installed at: /switch/sphaira/sphaira.nro~[Release notes: And a QR code for its GitHub page] notes~[Choose a version: Also an older one] versions~[Homebrew menu: Open Sphaira in place of hbmenu, on] menu~' switch/sphaira
mv $app app-aside
details "and when only that is there" 'NaGaa95~Its app is missing: Only the menu is left, /hbmenu.nro. Install puts the app back~[Release notes: And a QR code for its GitHub page] notes~[Choose a version: Also an older one] versions~[Homebrew menu: Open Sphaira in place of hbmenu, on] menu~' switch/sphaira
mv app-aside $app
run "knows that it is the menu" 'Your homebrew menu |  | The app. hbmenu is' known switch/sphaira texts
rm $sp/1.1.10.sphaira.zip
make_sphaira zip $sp/1.1.11.sphaira.zip 1.1.11
sphaira "updates the menu too" 'has 1.1.10 result 3 version 1.1.11 numbered 1 now has 1.1.11' install
cmp $app sd/hbmenu.nro
! cmp -s $app app-before
cmp menu-before sd/switch/hbmenu.nro
run "puts hbmenu back" 'changed other opened locked 1 error ""' menu off
cmp menu-before sd/hbmenu.nro
[ ! -e sd/switch/hbmenu.nro ] && [ -e $app ]
run "says when hbmenu is not there" 'not changed other opened locked 0 error "hbmenu is gone' menu off
mv sd/hbmenu.nro away
run "is not the only menu" 'not changed other opened locked 0 error "There is no hbmenu to go back to' menu on
[ ! -e sd/hbmenu.nro ]
mv away sd/hbmenu.nro
if [ "$(id -u)" != 0 ]; then
    chmod 555 sd
    run "changes nothing when a file cannot be replaced" 'not changed other opened locked 1 error "The SD card is full' menu on
    chmod 755 sd
    cmp menu-before sd/hbmenu.nro
    [ ! -e sd/switch/hbmenu.nro ]
fi
run "deletes it" deleted known switch/sphaira delete
[ ! -e $app ] && [ ! -e $video ]
cmp menu-before sd/hbmenu.nro
[ "$(cat $settings) $(cat sd/switch/sphaira/mine)" = "mine mine" ]
echo "ok: but nothing of the user's"
details "shows where it would be" 'NaGaa95~Not installed: It goes to /switch/sphaira/sphaira.nro~[Release notes: And a QR code for its GitHub page] notes~[Choose a version: Also an older one] versions~' switch/sphaira
run "cannot be the menu then" 'not changed other opened locked 0 error "Sphaira is not installed' menu on
rm sd/switch/sphaira/mine
sphaira "installs it again" 'none  result 3' install
run "deletes it with its folder" deleted known switch/sphaira delete
[ ! -e sd/switch/sphaira ]
echo "in the way" > sd/switch/sphaira
sphaira "changes nothing when it cannot be installed" 'none  result 0 version 1.1.11 numbered 1 now none  locked 1 error "The files could not be replaced' install
[ "$(cat sd/switch/sphaira)" = "in the way" ] && [ ! -e $video ]
rm -rf sd
mv sd-before sd

# The catalog.
rm -f sd/config/kaihen-manager/sources.txt
folder=release/test/catalog/main
mkdir -p $folder
catalog() {
    name=$1 text=$2
    shift 2
    run "$name" "$text" catalog "$@"
}
sources_are() {
    result=$(./test sources | tr '\n' '|')
    check "$1" "$2"
}
catalog "starts without a catalog" 'unknown plugins 0 sources 0'
catalog "minds no server without one" 'unknown failed plugins 0 sources 0' $server_url
sources_are "has the forks that it knows itself" 'ouncebrew/kaihen official|SeanHeuc/kaihen|Ben216k/kaihen|count 3'
cat > $folder/catalog.json <<'EOF'
{"format": 1, "later": [{}],
 "kaihen": [{"repository": "New/kaihen", "about": "With more", "later": 1}, {"repository": "a/b/c"},
            {"repository": "ouncebrew/kaihen", "about": "x"}, {"repository": "no-slash"}, 5,
            {"repository": "Plain/kaihen"}, {"repository": "Bad/about", "about": "a\nb"}],
 "plugins": [
  {"plugin": "status", "name": "Status", "author": "Someone", "repository": "Someone/status",
   "file": "status-switch2-*.zip", "about": "Shows a status", "after": "Open Status",
   "warning": "It talks to a server.", "later": {},
   "also": ["switch/status/", "switch/.overlays/status.ovl"]},
  {"plugin": "single", "name": "Single", "author": "Other", "repository": "Other/single",
   "file": "single.nso", "about": "One file"},
  {"plugin": "STATUS", "name": "Again", "author": "a", "repository": "a/b", "file": "a.zip", "about": "a"},
  {"plugin": "nx-ovlloader", "name": "Ultrahand", "author": "a", "repository": "a/b", "file": "a.zip", "about": "a"}
 ]}
EOF
catalog "downloads the catalog" 'known new plugins 2 sources 4' $server_url
result=$(./test catalog | tr '\n' '~')
check "keeps a copy of it" '[status] Status by Someone from Someone/status, status-switch2-*.zip: Shows a status|Open Status|It talks to a server. +switch/status/ +switch/.overlays/status.ovl~[single] Single by Other from Other/single, single.nso: One file||~known plugins 2 sources 4'
cmp $folder/catalog.json sd/config/kaihen-manager/catalog.json
sources_are "takes the forks from it, after the official one" 'ouncebrew/kaihen official|New/kaihen: With more|a/b|Plain/kaihen|count 4'
run "chooses one of them" saved choose New/kaihen
cp $folder/catalog.json catalog.good
for bad in '' '{' '[]' '{"format": 2, "plugins": []}' '{"plugins": []}' '{"format": "1"}'; do
    printf '%s' "$bad" > $folder/catalog.json
    catalog "keeps the old one instead of \"$bad\"" 'known damaged plugins 2 sources 4' $server_url
done
head -c 70000 /dev/zero | tr '\0' ' ' | cat - catalog.good > $folder/catalog.json
catalog "refuses one that is too large" 'known failed plugins 2 sources 4' $server_url
rm $folder/catalog.json
catalog "keeps the old one without a connection" 'known failed plugins 2 sources 4' $server_url
cmp catalog.good sd/config/kaihen-manager/catalog.json
mv sd/config/kaihen-manager/catalog.json sd/config/kaihen-manager/catalog.json.new
catalog "finds it after a power cut" 'known plugins 2 sources 4'
rm sd/config/kaihen-manager/catalog.json.new
sources_are "goes back to the official source without the chosen one" 'chosen ouncebrew/kaihen'
# An entry that breaks a rule is left out, and the one after it stays.
n=0
while read -r key value; do
    n=$((n + 1))
    python3 - "$key" "$value" > $folder/catalog.json <<'EOF'
import json, sys
def entry(name):
    return {"plugin": name, "name": "N", "author": "A", "repository": "a/b", "file": "a.zip", "about": "x"}
bad = entry("bad")
if sys.argv[2] == "-":
    del bad[sys.argv[1]]
else:
    bad[sys.argv[1]] = json.loads(sys.argv[2])
print(json.dumps({"format": 1, "plugins": [bad, entry("good")]}))
EOF
    ./test catalog $server_url > catalog.out
    [ "$(tail -1 catalog.out)" = "known new plugins 1 sources 0 " ] && grep -q '^\[good\]' catalog.out ||
        { echo "FAILED: takes $key $value: $(cat catalog.out)"; exit 1; }
done <<'EOF'
plugin -
plugin ""
plugin "../x"
plugin ".hidden"
plugin "a b"
plugin "LayeredFS"
plugin "nnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnn"
name -
name 5
name "nnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnn"
author -
repository -
repository "x"
repository "a/.."
file -
file "a.nro"
file ".zip"
file "a*b*.zip"
file "x/a.zip"
about -
about "a\tb"
about "a\u0000b"
after "a\u007fb"
warning ["x"]
also "switch/x/"
also [5]
also [""]
also ["switch"]
also ["switch/"]
also ["/switch/x"]
also ["switch//x"]
also ["switch/../kaihen/x"]
also ["switch/.overlays/"]
also ["Switch/.Packages/"]
also ["switch/.overlays/OVLMENU.ovl"]
also ["switch/kaihen-manager.nro"]
also ["switch/Kaihen-Manager/"]
also ["kaihen/bin/hen/main"]
also ["config/x.ini"]
also ["switch/a","switch/b","switch/c","switch/d","switch/e","switch/f","switch/g","switch/h","switch/i"]
EOF
echo "ok: leaves out $n kinds of bad entries"
python3 - > $folder/catalog.json <<'EOF'
import json
print(json.dumps({"format": 1, "kaihen": [{"repository": f"a/k{i}"} for i in range(40)], "plugins": [
    {"plugin": f"p{i}", "name": "N", "author": "A", "repository": "a/b", "file": "a.zip", "about": "x"}
    for i in range(50)]}))
EOF
catalog "has room for some only" 'known new plugins 32 sources 16' $server_url

# The apps from it.
cat > $folder/catalog.json <<'EOF'
{"format": 1, "plugins": [
  {"plugin": "good", "name": "Plugin", "author": "A", "repository": "a/b", "file": "a.zip", "about": "x"}],
 "apps": [
  {"app": "good", "name": "Good App", "author": "Someone", "repository": "Someone/good", "file": "good*.nro",
   "about": "Does good", "after": "Open it", "warning": "Mind it.", "also": ["ignored"]},
  {"app": "GOOD", "name": "Again", "author": "a", "repository": "a/b", "file": "a.nro", "about": "a"},
  {"app": "plain", "name": "Plain", "author": "a", "repository": "a/b", "file": "a.nro", "about": "a"},
  {"nro": "Tool-S2.nro", "name": "Tool", "author": "t", "repository": "t/tool", "file": "Tool-S2.nro", "about": "t"},
  {"nro": "tool-s2.nro", "name": "Again", "author": "t", "repository": "t/tool", "file": "Tool-S2.nro", "about": "t"}]}
EOF
catalog "has apps too" 'known new plugins 4 sources 0' $server_url
result=$(./test catalog | tr '\n' '~')
check "before the plugins" '[switch/good] Good App by Someone from Someone/good, good*.nro: Does good|Open it|Mind it.~[switch/plain] Plain by a from a/b, a.nro: a||~[switch/Tool-S2.nro] Tool by t from t/tool, Tool-S2.nro: t||~[good] Plugin by A from a/b, a.zip: x||~known'
cp $folder/catalog.json catalog.apps
n=0
while read -r key value; do
    n=$((n + 1))
    python3 - "$key" "$value" > $folder/catalog.json <<'EOF'
import json, sys
def entry(name):
    return {"app": name, "name": "N", "author": "A", "repository": "a/b", "file": "a.nro", "about": "x"}
bad = entry("bad")
if sys.argv[1] == "nro":
    del bad["app"]
bad[sys.argv[1]] = json.loads(sys.argv[2])
print(json.dumps({"format": 1, "apps": [bad, entry("good")]}))
EOF
    ./test catalog $server_url > catalog.out
    [ "$(tail -1 catalog.out)" = "known new plugins 1 sources 0 " ] && grep -q '^\[switch/good\]' catalog.out ||
        { echo "FAILED: takes the app with $key $value: $(cat catalog.out)"; exit 1; }
done <<'EOF'
app ""
app 5
app ".overlays"
app "../kaihen"
app "a/b"
app "Sphaira"
app "kaihen-manager"
app "KaiHEN-Manager2"
app "a.nro"
nro ""
nro 5
nro "a"
nro ".nro"
nro "a/a.nro"
nro "../a.nro"
nro "kaihen-manager.nro"
app "nnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnn"
file "a.zip"
file "a.nso"
file ".nro"
file "a*b*.nro"
file "x/a.nro"
about ""
EOF
echo "ok: leaves out $n kinds of bad apps"
cp catalog.apps $folder/catalog.json
catalog "gets the apps again" 'known new plugins 4 sources 0' $server_url
# Tips for the screen behind Info. The screen has room for 8 facts.
python3 - catalog.apps > $folder/catalog.json <<'EOF'
import json, sys
catalog = json.load(open(sys.argv[1]))
tip = {"for": "good app", "title": "Tip", "text": "Do this"}
catalog["tips"] = [tip, {**tip, "title": "Plugin", "plugin": "good"}, 5, {}, {**tip, "text": ""},
                   {**tip, "title": "t" * 40}, {**tip, "text": "a\nb"}, {**tip, "plugin": 5},
                   {**tip, "for": "Tool", "title": "Of Tool"}] + [{**tip, "for": "Plain"}] * 60
print(json.dumps(catalog))
EOF
catalog "gets tips" 'known new plugins 4 sources 0' $server_url
details "shows an app's tips" '~Not installed: It goes to /switch/good/good.nro~Tip: Do this~Plugin: Not installed. Do this~[Release notes: ' switch/good
mkdir -p "$plugins/good"
echo "NSO0 plugin" > "$plugins/good/good.nso"
details "and whether its plugin is installed" 'Plugin: Installed. Do this~[Release notes: ' switch/good
details "and where a plugin is" 'About: x, by A~Installed at: /kaihen/plugins/good~[Release notes: ' good
rm -r "$plugins/good"
details "and those of one in /switch" '~Not installed: It goes to /switch/Tool-S2.nro~Of Tool: Do this~[Release notes: ' switch/Tool-S2.nro
result=$(./test known switch/plain details | tr '~' '\n' | grep -c .)
[ "$result" = 10 ] || { echo "FAILED: $result lines"; exit 1; }
details "and no more than fit" 'Tip: Do this~[Release notes: And a QR code for its GitHub page] notes~[Choose a version: Also an older one] versions~' switch/plain
cp catalog.apps $folder/catalog.json
catalog "gets a list without tips" 'known new plugins 4 sources 0' $server_url
good=release/Someone/good
app=sd/switch/good/good.nro
mkdir -p $good
rm -rf sd/switch/good
# good_app TAG VERSION CONSOLE
good_app() {
    python3 "$here/tests/sphaira.py" app "$good/good-$1.nro" "Good App" "$2" "$3"
    echo "good-$1.nro" > "$good/$1.release"
}
app() {
    name=$1 text=$2
    shift 2
    run "$name" "$text" known switch/good $server_url "$@"
}
good_app v2.2.9 2.2.9 1
app "finds an app" 'none  result 2 version 2.2.9 numbered 1 now none'
app "refuses one for Switch 1" 'now none  locked 0 error "The release has no Good App for Switch 2' install
echo "no app" > $good/good-v2.2.9.nro
app "and what is none" 'now none  locked 0 error "The release has no Good App for Switch 2' install
good_app v2.2.9 2.2.9 2
touch $good/good-v2.2.9.bad
app "and a damaged download" 'now none  locked 0 error "The downloaded file is damaged' install
rm $good/good-v2.2.9.bad
[ ! -e sd/switch/good ] && [ ! -e sd/kaihen/kaihen-manager ]
app "installs an app" 'none  result 3 version 2.2.9 numbered 1 now has 2.2.9 locked 1 error ""' install
cmp $good/good-v2.2.9.nro $app
[ "$(find sd/switch/good | wc -l)" -eq 2 ] && [ ! -e sd/kaihen/kaihen-manager ]
app "is up to date" 'has 2.2.9 result 1 version 2.2.9'
run "says what it does, and what to do then" 'Does good | Open it | The app. Its settings' known switch/good texts
run "knows which file of it to open" 'sd/switch/good/good.nro there' known switch/good program
run "also without a text for it" 'a |  | The app.' known switch/plain texts
echo mine > sd/switch/good/settings.json
sleep 1
good_app v2.2.10 2.2.10 2
app "updates it" 'has 2.2.9 result 3 version 2.2.10 numbered 1 now has 2.2.10 locked 1 error ""' install
app "lists its versions" 'versions 2 [2.2.10 latest installed] [2.2.9] error ""' versions
app "goes back to an older one" 'has 2.2.10 result 3 version 2.2.9 numbered 1 now has 2.2.9 locked 1 error ""' install 2.2.9
cmp $good/good-v2.2.9.nro $app
[ "$(cat sd/switch/good/settings.json)" = mine ]
app "and knows that it did" 'versions 2 [2.2.10 latest] [2.2.9 installed] error ""' versions
python3 "$here/tests/sphaira.py" app $app "Good App" "2.2.10 beta" 2
app "also one that writes its version in another way" 'versions 2 [2.2.10 latest installed] [2.2.9] error ""' versions
python3 "$here/tests/sphaira.py" app $app "Good App" 2.3.0 2
app "leaves one that has updated itself" 'has 2.3.0 result 1 version 2.2.10'
python3 "$here/tests/sphaira.py" app $app "Good App" 2.2.10 1
app "does not count one for Switch 1" 'none  result 2 version 2.2.10'
mkdir -p "$plugins/good"
echo "NSO0 plugin" > "$plugins/good/good.nso"
run "deletes an app" deleted known switch/good delete
[ ! -e $app ] && [ "$(cat sd/switch/good/settings.json)" = mine ] && [ -e "$plugins/good/good.nso" ]
echo "ok: but not its settings, or a plugin with the same name"
rm sd/switch/good/settings.json
app "installs it again" 'none  result 3' install
run "deletes it with its folder" deleted known switch/good delete
[ ! -e sd/switch/good ] && [ -d sd/switch ]
echo "in the way" > sd/switch/good
app "changes nothing when it cannot be installed" 'now none  locked 1 error "The file could not be replaced' install
[ "$(cat sd/switch/good)" = "in the way" ] && [ ! -e sd/kaihen/kaihen-manager ]
rm -rf sd/switch/good "$plugins/good"
# One that is a file in /switch: also one that the user has copied there.
tool() {
    name=$1 text=$2
    shift 2
    run "$name" "$text" known switch/Tool-S2.nro "$@"
}
mkdir -p release/t/tool
python3 "$here/tests/sphaira.py" app release/t/tool/Tool-S2.nro Tool 1.1.0 2
echo Tool-S2.nro > release/t/tool/1.1.0.release
before=$(find sd/switch | sort)
tool "finds an app for /switch" 'none  result 2 version 1.1.0' $server_url
tool "installs it there" 'none  result 3 version 1.1.0 numbered 1 now has 1.1.0 locked 1 error ""' $server_url install
cmp release/t/tool/Tool-S2.nro sd/switch/Tool-S2.nro
[ "$(find sd/switch | sort)" = "$(printf '%s\nsd/switch/Tool-S2.nro\n' "$before" | sort)" ]
tool "opens it there" 'sd/switch/Tool-S2.nro there' program
python3 "$here/tests/sphaira.py" app sd/switch/Tool-S2.nro Tool 1.0.0 2
tool "knows one that the user has copied" 'has 1.0.0 result 2 version 1.1.0' $server_url
# Those installed, all at once.
good_app v2.2.10 2.2.10 2
mkdir -p sd/switch/good
cp $good/good-v2.2.10.nro $app
kept=sd/config/kaihen-manager/latest.json
updates_again() {
    run "$1" "$2" updates "$3" ${4:+"$4"}
}
updates() {
    rm -f $kept
    updates_again "$@"
    rm -f $kept
}
updates "looks for all updates at once" 'asks 2 | Good App 2.2.10 >= 2.2.10 | Tool 1.0.0 < 1.1.0 | then 0' $server_url
# GitHub answers only 60 questions per hour, so the answers are kept.
updates_again "asks at first" 'asks 2 | Good App 2.2.10 >= 2.2.10 | Tool 1.0.0 < 1.1.0 | then 0' $server_url
updates_again "and not again soon" 'asks 0 | Good App 2.2.10 >= 2.2.10 | Tool 1.0.0 < 1.1.0 | then 0' http://127.0.0.1:1
cp sd/switch/Tool-S2.nro tool-before
cp release/t/tool/Tool-S2.nro sd/switch/Tool-S2.nro
updates_again "but sees that the update was installed" 'asks 0 | Good App 2.2.10 >= 2.2.10 | Tool 1.1.0 >= 1.1.0 | then 0' http://127.0.0.1:1
mv tool-before sd/switch/Tool-S2.nro
cp $kept kept-before
python3 - $kept <<'EOF'
import json, sys
kept = json.load(open(sys.argv[1]))
next(a for a in kept["answers"] if a["repository"] == "t/tool")["file"] = "Tool-S1.nro"
json.dump(kept, open(sys.argv[1], "w"))
EOF
updates_again "asks when the catalog has another file for it" 'asks 1 | Good App 2.2.10 >= 2.2.10 | Tool 1.0.0 < 1.1.0 | then 0' $server_url
cp kept-before $kept
mkdir sd/switch/plain
python3 "$here/tests/sphaira.py" app sd/switch/plain/plain.nro Plain 1.0.0 2
updates_again "asks only about what is new" 'asks 1 | Good App 2.2.10 >= 2.2.10 | Plain 1.0.0 ?  | Tool 1.0.0 < 1.1.0 | then 1' $server_url
cmp kept-before $kept
updates "also when one has no releases" 'asks 3 | Good App 2.2.10 >= 2.2.10 | Plain 1.0.0 ?  | Tool 1.0.0 < 1.1.0 | then 1' $server_url
updates "stops when it shall, and asks for the rest later" 'asks 3 | Good App 2.2.10 >= 2.2.10 | Plain 1.0.0 ?  | Tool 1.0.0 ?  | then 2' $server_url 1
mv $good good-aside
updates "stops when two have no answer" 'asks 3 | Good App 2.2.10 ?  | Plain 1.0.0 ?  | Tool 1.0.0 ?  | then 3' $server_url
mv good-aside $good
updates "says nothing without a connection" 'asks 3 | Good App 2.2.10 ?  | Plain 1.0.0 ?  | Tool 1.0.0 ?  | then 3' http://127.0.0.1:1
rm -r sd/switch/plain sd/switch/good
tool "and updates it" 'has 1.0.0 result 3 version 1.1.0 numbered 1 now has 1.1.0 locked 1 error ""' $server_url install
cmp release/t/tool/Tool-S2.nro sd/switch/Tool-S2.nro
tool "and deletes it" deleted delete
[ -d sd/switch ] && [ "$(find sd/switch | sort)" = "$before" ] || { echo "FAILED: $(ls -R sd/switch)"; exit 1; }
rm -r release/t

# The plugins from it.
cp catalog.good $folder/catalog.json
catalog "gets it again" 'known new plugins 2 sources 4' $server_url
two_plugins
flag_kaihen
status=release/Someone/status
mkdir -p $status release/Other/single
# publish TAG DATE [FILE...]: a release of Status, with these files beside the usual ones. A
# file that begins with - is left out.
publish() {
    python3 - "$status/status-switch2-$1.zip" "$@" <<'EOF'
import sys, zipfile
target, tag, date, *more = sys.argv[1:]
files = ["kaihen/plugins/status/status.nso", "kaihen/plugins/status/data/names.txt",
         "switch/status/status.nro", "switch/.overlays/status.ovl", "README.md"]
files = [f for f in files if "-" + f not in more] + [f for f in more if f[0] != "-"]
with zipfile.ZipFile(target, "w", zipfile.ZIP_DEFLATED) as result:
    for name in files:
        result.writestr(name, ("NSO0 " if name.endswith(".nso") else "") + f"{tag} {name}")
EOF
    echo "status-switch2-$1.zip" > "$status/$1.release"
    touch -t "$2" "$status/status-switch2-$1.zip"
}
known() {
    name=$1 text=$2 plugin=$3
    shift 3
    run "$name" "$text" known "$plugin" $server_url "$@"
}
card() {
    (cd sd && find kaihen/plugins switch config/kaihen-manager/plugins -type f 2> /dev/null | sort | xargs echo)
}
rm -rf sd/switch
mkdir -p sd/switch
before=$(card)
known "says that a plugin has no release" 'none  result 0 version ' status
known "and has no versions then" 'versions 0 error "' status versions
publish v1.1.10-s2.2 202612290900
known "finds a release by a part of its file's name" 'none  result 2 version 1.1.10-s2.2 ' status
echo other > $status/status-switch1-1.zip
printf 'status-switch1-1.zip\nstatus.nso\n' > $status/v9.release
echo other > $status/status.nso
touch -t 202612300900 $status/status-switch1-1.zip $status/status.nso
known "not one that only has other files" 'version 1.1.10-s2.2 ' status
rm $status/v9.release
for file in kaihen/bin/hen/main kaihen/plugins/other/other.nso ../outside switch/kaihen-manager.nro \
    switch/.overlays/ovlmenu.ovl switch/.overlays/other.ovl switch/status.nro atmosphere/x/y \
    config/kaihen-manager/state.json switch/status/../../kaihen/system.json \
    kaihen/plugins/status.nso KAIHEN/plugins/STATUS/status.NSO switch/STATUS/status.nro; do
    publish v1.1.10-s2.2 202612290900 $file
    result=$(./test known status $server_url install | tail -2 | tr '\n' '|')
    check "refuses a release with $file" "locked 0 error \"The release has a file that this app does not expect:|$file\"|"
done
publish v1.1.10-s2.2 202612290900 -kaihen/plugins/status/status.nso
known "refuses one without the plugin" 'locked 0 error "The release does not have the plugin status' status install
echo "no plugin" > release/Other/single/single.nso
echo single.nso > release/Other/single/2.0.release
known "also when it is no program" 'version 2.0 numbered 1 now none  locked 0 error "The release does not have the plugin single' single install
echo zip > $status/status-switch2-v1.1.10-s2.2.zip
known "refuses a damaged zip" 'locked 0 error "The release could not be unpacked' status install
publish v1.1.10-s2.2 202612290900
touch $status/status-switch2-v1.1.10-s2.2.bad
known "refuses a damaged download" 'locked 0 error "The downloaded file is damaged' status install
rm $status/status-switch2-v1.1.10-s2.2.bad
result=$(card)
[ "$result" = "$before" ] && [ ! -e outside ] && [ ! -e sd/atmosphere ] || { echo "FAILED: $result"; exit 1; }
echo "ok: installed nothing of these"

publish v1.1.10-s2.2 202612290900 kaihen/plugins/status/flags/manual.flag \
    kaihen/plugins/status/toolbox.json __MACOSX/switch/x switch/status/old/help.txt
known "installs a plugin of the catalog" 'none  result 3 version 1.1.10-s2.2 numbered 1 now has 1.1.10-s2.2 locked 1 error ""' status install
result=$(card)
check "with only the files that belong to it" "config/kaihen-manager/plugins/status.json kaihen/plugins/loose.nso kaihen/plugins/status/data/names.txt kaihen/plugins/status/status.nso kaihen/plugins/status/toolbox.json kaihen/plugins/zebra/zebra.nso switch/.overlays/status.ovl switch/status/old/help.txt switch/status/status.nro"
known "knows that it is there" 'has 1.1.10-s2.2 result 1 version 1.1.10-s2.2' status
updates "looks for updates of plugins too" 'asks 1 | Status 1.1.10-s2.2 >= 1.1.10-s2.2 | then 0' $server_url
publish v1.1.9 202612280900
known "does not go back to an older release" 'has 1.1.10-s2.2 result 1 version 1.1.10-s2.2' status
touch -t 202612310900 $status/status-switch2-v1.1.9.zip
touch $status/v1.1.9.pre
known "nor on to a prerelease" 'has 1.1.10-s2.2 result 1 version 1.1.10-s2.2' status
known "but lists it" 'versions 2 [1.1.9 pre] [1.1.10-s2.2 latest installed] error ""' status versions
rm $status/v1.1.9.*
publish v1.1.10-s2.2 202612290900 README2.md
known "sees that its authors replaced the file" 'has 1.1.10-s2.2 result 2 version 1.1.10-s2.2' status

echo mine | tee "$plugins/status/toolbox.json" "$plugins/status/own.txt" sd/switch/status/own.txt \
    sd/switch/.overlays/other.ovl > /dev/null
plugin "turns off its automatic start" done status off
publish v1.1.10-s2.3 202612300900 kaihen/plugins/status/toolbox.json -switch/.overlays/status.ovl
updates "and finds one" 'asks 1 | Status 1.1.10-s2.2 < 1.1.10-s2.3 | then 0' $server_url
mkdir -p "$plugins/single"
echo "NSO0 mine" > "$plugins/single/single.nso"
updates "but asks for none whose version is unknown" 'asks 1 | Status 1.1.10-s2.2 < 1.1.10-s2.3 | Single  ?  | then 0' $server_url
rm -r "$plugins/single"
known "updates it, whatever its version is" 'has 1.1.10-s2.2 result 3 version 1.1.10-s2.3 numbered 1 now has 1.1.10-s2.3 locked 1 error ""' status install
result=$(card)
check "removes what the new one no longer has, and nothing of the user" "config/kaihen-manager/plugins/status.json kaihen/plugins/loose.nso kaihen/plugins/status/data/names.txt kaihen/plugins/status/flags/manual.flag kaihen/plugins/status/own.txt kaihen/plugins/status/status.nso kaihen/plugins/status/toolbox.json kaihen/plugins/zebra/zebra.nso switch/.overlays/other.ovl switch/status/own.txt switch/status/status.nro"
[ "$(cat "$plugins/status/toolbox.json" sd/switch/status/own.txt sd/switch/.overlays/other.ovl | xargs echo)" = "mine mine mine" ]
[ "$(cat "$plugins/status/status.nso")" = "NSO0 v1.1.10-s2.3 kaihen/plugins/status/status.nso" ]
plugins_are "leaves its automatic start off" '[loose] on|[status] off|[zebra] on|count 3'

# An older version again.
now=$(card)
known "lists the versions of a plugin" 'versions 2 [1.1.10-s2.3 latest installed] [1.1.10-s2.2] error ""' status versions
known "goes back to an older one" 'has 1.1.10-s2.3 result 3 version 1.1.10-s2.2 numbered 1 now has 1.1.10-s2.2 locked 1 error ""' status install 1.1.10-s2.2
[ "$(cat "$plugins/status/status.nso")" = "NSO0 v1.1.10-s2.2 kaihen/plugins/status/status.nso" ]
[ -e sd/switch/.overlays/status.ovl ]
[ "$(cat "$plugins/status/toolbox.json" sd/switch/status/own.txt sd/switch/.overlays/other.ovl | xargs echo)" = "mine mine mine" ]
plugins_are "and leaves the automatic start as it is" '[loose] on|[status] off|[zebra] on|count 3'
known "and knows that it did" 'versions 2 [1.1.10-s2.3 latest] [1.1.10-s2.2 installed] error ""' status versions
updates "and that there is a newer one" 'asks 1 | Status 1.1.10-s2.2 < 1.1.10-s2.3 | then 0' $server_url
known "which it can update to again" 'has 1.1.10-s2.2 result 3 version 1.1.10-s2.3 numbered 1 now has 1.1.10-s2.3 locked 1 error ""' status install
[ "$(card)" = "$now" ] || { echo "FAILED: other files than before: $(card)"; exit 1; }

# Versions that the catalog says to avoid.
# avoid NAME JSON: gets the catalog with this list of them.
avoid() {
    python3 - "$2" > $folder/catalog.json <<'EOF'
import json, sys
print(json.dumps({**json.load(open("catalog.good")), "avoid": json.loads(sys.argv[1])}))
EOF
    catalog "$1" 'known new plugins 2 sources 4' $server_url
}
broken='{"for": "status", "version": "v1.1.10-s2.3", "why": "Stops by itself"}'
avoid "gets a version to avoid" "[$broken]"
details "says that the installed version has a problem" '~Version: 1.1.10-s2.3~Known problem: ! Stops by itself. Choose another version~Installed at: ' status
known "marks it among the versions" 'versions 2 [1.1.10-s2.3 installed avoid: Stops by itself] [1.1.10-s2.2 latest] error ""' status versions
updates "offers an older one instead" 'asks 1 | Status 1.1.10-s2.3! < 1.1.10-s2.2 | then 0' $server_url
known "installs that one" 'has 1.1.10-s2.3 result 3 version 1.1.10-s2.2 not 1.1.10-s2.3 numbered 1 now has 1.1.10-s2.2 locked 1 error ""' status install
known "does not offer the one to avoid" 'has 1.1.10-s2.2 result 1 version 1.1.10-s2.2 not 1.1.10-s2.3 ' status
details "says nothing about a good version" '~Version: 1.1.10-s2.2~Installed at: ' status
publish v1.1.10-s2.4 202612301000
known "offers the one that comes after it" 'has 1.1.10-s2.2 result 2 version 1.1.10-s2.4 numbered 1 ' status
touch $status/v1.1.10-s2.4.pre
known "but not a prerelease" 'result 1 version 1.1.10-s2.2 not 1.1.10-s2.3 ' status
avoid "gets two to avoid" "[$broken, {\"for\": \"Status\", \"version\": \"1.1.10-s2.2\", \"why\": \"x\"}]"
known "takes a prerelease when all others have a problem" 'has 1.1.10-s2.2 result 2 version 1.1.10-s2.4 pre numbered 1 ' status
rm $status/v1.1.10-s2.4.* $status/status-switch2-v1.1.10-s2.4.zip
known "offers none when all have one" 'has 1.1.10-s2.2 result 0 version  numbered 1 now has 1.1.10-s2.2 locked 0 error "All releases of Status have a known problem. Info lists them under Choose a version."' status
known "but still lists them" 'versions 2 [1.1.10-s2.3 avoid: Stops by itself] [1.1.10-s2.2 installed avoid: x] error ""' status versions
known "and installs the one that the user chose" 'has 1.1.10-s2.2 result 3 version 1.1.10-s2.3 numbered 1 now has 1.1.10-s2.3 locked 1 error ""' status install 1.1.10-s2.3
known "also back" 'now has 1.1.10-s2.2 locked 1 error ""' status install 1.1.10-s2.2
# An answer from before the list had it.
rm -f $kept
avoid "gets none to avoid" '[]'
updates_again "offers the new version" 'asks 1 | Status 1.1.10-s2.2 < 1.1.10-s2.3 | then 0' $server_url
avoid "gets it later" "[$broken]"
updates_again "and then no longer" 'asks 1 | Status 1.1.10-s2.2 >= 1.1.10-s2.2 | then 0' $server_url
updates_again "and asks only once" 'asks 0 | Status 1.1.10-s2.2 >= 1.1.10-s2.2 | then 0' http://127.0.0.1:1
rm -f $kept
for bad in '{}' '5' "{\"list\": $broken}" "[5, {}, [$broken]]" \
    '[{"for": "Status", "version": "v1.1.10-s2.3"}]' '[{"for": "Status", "why": "x"}]' \
    '[{"version": "v1.1.10-s2.3", "why": "x"}]' \
    '[{"for": "Other", "version": "v1.1.10-s2.3", "why": "x"}]' \
    '[{"for": "Status", "version": 5, "why": "x"}]' \
    '[{"for": "Status", "version": "v1.1.10-s2.3", "why": "a\nb"}]' \
    '[{"for": "Status", "version": "v1.1.10-s2.3", "why": ""}]' \
    '[{"for": "Status", "version": "v1.1.10-s2.3-and-a-very-long-end", "why": "x"}]'; do
    avoid "reads $bad" "$bad" > avoid.out || { cat avoid.out; exit 1; }
    known "takes no version from $bad" 'versions 2 [1.1.10-s2.3 latest] [1.1.10-s2.2 installed] ' status versions
done
avoid "leaves out only what is wrong" "[5, {}, {\"for\": \"Status\"}, $broken]"
known "and takes the rest" 'versions 2 [1.1.10-s2.3 avoid: Stops by itself] [1.1.10-s2.2 latest installed] ' status versions
cp catalog.good $folder/catalog.json
catalog "gets the list without them" 'known new plugins 2 sources 4' $server_url
known "and offers it again" 'has 1.1.10-s2.2 result 3 version 1.1.10-s2.3 numbered 1 now has 1.1.10-s2.3 locked 1 error ""' status install
[ "$(card)" = "$now" ] || { echo "FAILED: other files than before: $(card)"; exit 1; }

# What it began with comes back when a file cannot be replaced.
publish v1.1.10-s2.4 202612301000 switch/status/data/x
echo "in the way" > sd/switch/status/data
cp -r sd sd-before-failure
known "puts the old files back after a failure" 'has 1.1.10-s2.3 result 0 version 1.1.10-s2.4 numbered 1 now has 1.1.10-s2.3 locked 1 error "The files could not be replaced' status install
diff -r sd-before-failure sd
rm -r sd-before-failure sd/switch/status/data

echo "NSO0 mine" > "$plugins/status/status.nso"
known "does not know a plugin that somebody replaced" 'has  result 2 version 1.1.10-s2.4' status
known "but updates it" 'has  result 3 version 1.1.10-s2.4 numbered 1 now has 1.1.10-s2.4' status install

# Deleting it. The record is only text: it must not make the app delete anything else.
python3 - sd/config/kaihen-manager/plugins/status.json <<'EOF'
import json, sys
record = json.load(open(sys.argv[1]))
record["files"] += ["kaihen/system.json", "switch/../kaihen/system.json", "switch/kaihen-manager.nro",
                    "kaihen/plugins/zebra/zebra.nso", "/hbmenu.nro", "hbmenu.nro", "", 5]
json.dump(record, open(sys.argv[1], "w"))
EOF
echo mine > sd/switch/kaihen-manager.nro
rm $folder/catalog.json
cp -r sd sd-with-status
run "deletes it" deleted known status delete
result=$(card)
check "with all that it came with, and nothing else" "kaihen/plugins/loose.nso kaihen/plugins/zebra/zebra.nso switch/.overlays/other.ovl switch/kaihen-manager.nro switch/status/own.txt"
[ -e sd/kaihen/system.json ] && [ -e sd/hbmenu.nro ]
known "and can install it again" 'none  result 2 version 1.1.10-s2.4' status
rm -r sd
mv sd-with-status sd
rm sd/switch/status/own.txt sd/config/kaihen-manager/catalog.json
run "deletes it without the catalog as well" 'own deleted' remove status
[ ! -e sd/switch/status ] && [ -d sd/switch/.overlays ] && [ ! -e sd/switch/.overlays/status.ovl ]
run "and a plugin that the user copied there" deleted remove loose
plugins_are "but no other one" '[zebra] on|count 1'
cp catalog.good sd/config/kaihen-manager/catalog.json

# A release without a zip, and one that the user already has.
python3 "$here/tests/nso.py" release/Other/single/single.nso packed 2.0.0 ''
known "installs a single file" 'none  result 3 version 2.0 numbered 1 now has 2.0' single install
cmp release/Other/single/single.nso "$plugins/single/single.nso"
rm sd/config/kaihen-manager/plugins/single.json
known "offers it when it did not install that one" 'has  result 2 version 2.0' single
old_kaihen
known "installs it with an older kaiHEN" 'now has 2.0' single install
rm "$plugins/single/single.nso"
known "misses it" 'none  result 2 version 2.0' single
known "puts it where that one starts it" 'none  result 3 version 2.0 numbered 1 now has 2.0' single install
[ -f "$plugins/single.nso" ]
flag_kaihen

finished=1
echo "All tests passed."
