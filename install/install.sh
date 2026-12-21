#!/bin/sh
# SPDX-License-Identifier: Apache-2.0
# User installation from a pinned, complete local CX application SDK asset.
set -eu
cx_json=false
for cx_argument do [ "$cx_argument" != --json ] || cx_json=true; done
cx_action=install cx_prefix=${CX_INSTALL-} cx_from= cx_pin= cx_version= cx_channel= cx_no_path=false cx_purge=false
cx_failure_reported=false
cx_stage= cx_locked=false cx_path_changed=false cx_current= cx_previous= cx_smoke=false
cx_quote() {
    printf '"'; cx_text=$1
    while [ -n "$cx_text" ]; do
        cx_char=${cx_text%"${cx_text#?}"}; cx_text=${cx_text#?}
        case $cx_char in '"') printf '%s' '\"';; '\') printf '%s' '\\';; *) printf '%s' "$cx_char";; esac
    done
    printf '"'
}
cx_error_record() {
    cx_code=$1 cx_message=$2 cx_error_exit=${3-1}
    if $cx_json; then
        printf '{"format":"cx-error/1","schema":1,"ok":false,"status":"failed","command":"install","exitCode":%s,"error":{"code":' "$cx_error_exit"
        cx_quote "$cx_code"; printf ',"message":'; cx_quote "$cx_message"; printf '},"diagnostics":[]}\n'
    else printf 'cx-install[%s] %s\n' "$cx_code" "$cx_message" >&2; fi
}
cx_fail() { cx_failure_reported=true; cx_error_record "$1" "$2"; exit 1; }
cx_cleanup() {
    cx_exit=$?
    if [ "$cx_exit" -ne 0 ] && ! $cx_failure_reported; then
        cx_error_record io 'installation I/O or platform operation failed; inspect the activation receipt' "$cx_exit"
    fi
    [ -z "$cx_stage" ] || rm -rf -- "$cx_stage" 2>/dev/null || :
    if $cx_locked; then rmdir -- "$cx_prefix/.install-lock" 2>/dev/null || :; fi
    return "$cx_exit"
}
trap cx_cleanup 0
trap 'exit 130' INT
trap 'exit 143' HUP TERM
cx_sha_valid() { [ ${#1} -eq 64 ] && case $1 in *[!0-9a-f]*) return 1;; *) return 0;; esac; }
cx_hash() { cx_h=$(sha256sum -- "$1") || cx_fail integrity 'cannot hash installation input'; printf '%s\n' "${cx_h%% *}"; }
cx_safe_path() {
    case $1 in ''|/*|*'//'*|../*|*/../*|*/..|./*|*/./*|*/.|*[!A-Za-z0-9_+.,@%=/~-]*) return 1;; *) return 0;; esac
}
cx_read_record() {
    cx_meta=$1 cx_record_pin=$2
    cx_sha_valid "$cx_record_pin" || cx_fail arguments 'record-sha256 must be 64 lowercase hexadecimal characters'
    [ ! -L "$cx_meta/install.cx" ] && [ -f "$cx_meta/install.cx" ] || cx_fail integrity 'missing asset record'
    [ "$(wc -c < "$cx_meta/install.cx")" -le 4096 ] || cx_fail integrity 'asset record is too large'
    [ "$(cx_hash "$cx_meta/install.cx")" = "$cx_record_pin" ] || cx_fail integrity 'asset record digest mismatch'
    cx_seen=' ' cx_format= cx_host= cx_release= cx_release_channel= cx_sdk= cx_files_sha= cx_links_sha= cx_paths_sha= cx_script_sha=
    while IFS=' ' read -r cx_key cx_value cx_extra; do
        [ -n "$cx_key" ] && [ -n "$cx_value" ] && [ -z "$cx_extra" ] || cx_fail integrity 'invalid asset record field'
        case $cx_seen in *" $cx_key "*) cx_fail integrity 'duplicate asset record field';; esac
        cx_seen="$cx_seen$cx_key "
        case $cx_key in
            format) cx_format=$cx_value;; host) cx_host=$cx_value;; version) cx_release=$cx_value;;
            channel) cx_release_channel=$cx_value;; sdk_sha256) cx_sdk=$cx_value;; files_sha256) cx_files_sha=$cx_value;;
            links_sha256) cx_links_sha=$cx_value;; paths_sha256) cx_paths_sha=$cx_value;; script_sha256) cx_script_sha=$cx_value;;
            *) cx_fail integrity 'unknown asset record field';;
        esac
    done < "$cx_meta/install.cx"
    [ "$cx_format" = cx-install-asset/1 ] && [ "$cx_host" = linux-x64 ] || cx_fail unsupported-platform 'a linux-x64 installer asset is required'
    case $cx_release in ''|*[!A-Za-z0-9.+_-]*) cx_fail integrity 'invalid release version';; esac
    case $cx_release_channel in stable|preview) :;; *) cx_fail integrity 'invalid release channel';; esac
    for cx_digest in "$cx_sdk" "$cx_files_sha" "$cx_links_sha" "$cx_paths_sha" "$cx_script_sha"; do
        cx_sha_valid "$cx_digest" || cx_fail integrity 'invalid or missing asset digest'
    done
    [ "$(cx_hash "$cx_meta/files.tsv")" = "$cx_files_sha" ] && [ "$(cx_hash "$cx_meta/links.tsv")" = "$cx_links_sha" ] &&
        [ "$(cx_hash "$cx_meta/paths.bin")" = "$cx_paths_sha" ] || cx_fail integrity 'asset inventory digest mismatch'
}
cx_verify_tree() {
    cx_tree=$1
    [ -d "$cx_tree" ] && [ ! -L "$cx_tree" ] || cx_fail integrity 'SDK tree is missing or linked'
    cx_tree=$(CDPATH= cd -P -- "$cx_tree" && pwd)
    [ "$(cx_hash "$cx_tree/toolchain.json")" = "$cx_sdk" ] || cx_fail integrity 'SDK manifest digest mismatch'
    : > "$cx_stage/checksums"
    cx_tab=$(printf '\t')
    while IFS="$cx_tab" read -r cx_file_sha cx_exec cx_file cx_extra; do
        cx_sha_valid "$cx_file_sha" && cx_safe_path "$cx_file" && [ -z "$cx_extra" ] || cx_fail integrity 'invalid regular-file inventory'
        [ ! -L "$cx_tree/$cx_file" ] && [ -f "$cx_tree/$cx_file" ] || cx_fail integrity 'missing or linked SDK file'
        cx_parent=$(dirname -- "$cx_tree/$cx_file")
        [ "$(readlink -f -- "$cx_parent")" = "$cx_parent" ] || cx_fail integrity 'SDK file has a linked ancestor'
        case $cx_exec in 1) [ -x "$cx_tree/$cx_file" ] || cx_fail integrity 'SDK executable permission missing';;
            0) [ ! -x "$cx_tree/$cx_file" ] || cx_fail integrity 'SDK file has unexpected executable permission';;
            *) cx_fail integrity 'invalid executable flag';; esac
        printf '%s  %s\n' "$cx_file_sha" "$cx_file" >> "$cx_stage/checksums"
    done < "$cx_meta/files.tsv"
    (cd "$cx_tree" && sha256sum -c -- "$cx_stage/checksums") > "$cx_stage/file-verification.log" 2>&1 || cx_fail integrity 'SDK file checksum verification failed'
    while IFS="$cx_tab" read -r cx_link cx_target cx_extra; do
        cx_safe_path "$cx_link" && [ -n "$cx_target" ] && [ -z "$cx_extra" ] || cx_fail integrity 'invalid symlink inventory'
        [ -L "$cx_tree/$cx_link" ] || cx_fail integrity 'SDK symlink is missing'
        readlink -z -- "$cx_tree/$cx_link" > "$cx_stage/link.actual" || cx_fail integrity 'cannot inspect SDK link'
        printf '%s\000' "$cx_target" > "$cx_stage/link.expected"
        cmp -s -- "$cx_stage/link.actual" "$cx_stage/link.expected" || cx_fail integrity 'SDK link target changed'
        cx_resolved=$(readlink -f -- "$cx_tree/$cx_link") || cx_fail integrity 'SDK link cannot resolve'
        case $cx_resolved in "$cx_tree"/*) :;; *) cx_fail integrity 'SDK link escapes its directory';; esac
    done < "$cx_meta/links.tsv"
    find "$cx_tree" -mindepth 1 ! -type d -printf '%P\0' > "$cx_stage/paths.raw" || cx_fail integrity 'cannot enumerate SDK members'
    LC_ALL=C sort -z -- "$cx_stage/paths.raw" > "$cx_stage/paths.actual" || cx_fail integrity 'cannot order SDK members'
    cmp -s -- "$cx_stage/paths.actual" "$cx_meta/paths.bin" || cx_fail integrity 'untracked or missing SDK member'
}
cx_read_active() {
    cx_current= cx_previous=
    if [ -f "$cx_prefix/state/active" ]; then IFS= read -r cx_current < "$cx_prefix/state/active"; cx_sha_valid "$cx_current" || cx_fail integrity 'invalid active SDK record'; fi
    if [ -f "$cx_prefix/state/previous" ]; then IFS= read -r cx_previous < "$cx_prefix/state/previous"; cx_sha_valid "$cx_previous" || cx_fail integrity 'invalid previous SDK record'; fi
}
cx_activate() {
    cx_next=$1
    if [ "$cx_current" != "$cx_next" ]; then
        if [ -n "$cx_current" ]; then printf '%s\n' "$cx_current" > "$cx_stage/previous"; mv -f -- "$cx_stage/previous" "$cx_prefix/state/previous"; fi
        printf '%s\n' "$cx_next" > "$cx_stage/active"
        mv -f -- "$cx_stage/active" "$cx_prefix/state/active"
    fi
    cx_read_active
}
cx_result() {
    if $cx_json; then
        printf '{"format":"cx-install/1","ok":true,"status":"complete","exitCode":0,"action":'; cx_quote "$cx_action"
        printf ',"host":"linux-x64","version":'; cx_quote "${cx_release-}"
        printf ',"channel":'; cx_quote "${cx_release_channel-}"
        printf ',"sdkSha256":'; cx_quote "${cx_sdk-}"
        printf ',"prefix":'; cx_quote "$cx_prefix"; printf ',"current":'; cx_quote "$cx_current"
        printf ',"previous":'; cx_quote "$cx_previous"; printf ',"pathChanged":%s,"smokeTested":%s,"linuxMode":' "$cx_path_changed" "$cx_smoke"
        cx_quote "${CX_LINUX_MODE-default}"; printf '}\n'
    else printf 'CX %s: %s\n%s/bin\n' "$cx_action" "${cx_release-}" "$cx_prefix"; fi
}
while [ $# -gt 0 ]; do
    case $1 in
        --from|--record-sha256|--version|--channel|--prefix)
            [ $# -ge 2 ] || cx_fail arguments 'missing option value'
            case $1 in --from) cx_from=$2;; --record-sha256) cx_pin=$2;; --version) cx_version=$2;; --channel) cx_channel=$2;; --prefix) cx_prefix=$2;; esac; shift 2;;
        --offline|--json) shift;; --no-modify-path) cx_no_path=true; shift;; --rollback) cx_action=rollback; shift;;
        --uninstall) cx_action=uninstall; shift;; --purge) cx_purge=true; shift;;
        --help) printf '%s\n' 'CX user installer: --offline --from ASSET_DIR --record-sha256 SHA [--version VERSION] [--channel stable|preview] [--prefix DIR] [--no-modify-path] [--json]' 'Lifecycle: --rollback | --uninstall [--purge]. Local assets contain a complete verified host SDK. No administrator or compiler is required.'; exit 0;;
        *) cx_fail arguments 'unknown installer option';;
    esac
done
for cx_tool in sha256sum wc dirname readlink find sort cmp mkdir mktemp cp mv chmod rm rmdir uname grep cat sed; do
    command -v "$cx_tool" >/dev/null 2>&1 || cx_fail bootstrap 'a required base utility is missing'
done
[ "$(uname -s)" = Linux ] && [ "$(uname -m)" = x86_64 ] || cx_fail unsupported-platform 'only the tested Linux x86-64 host is supported'
if [ -z "$cx_prefix" ]; then
    if [ -n "${XDG_DATA_HOME-}" ]; then cx_prefix=$XDG_DATA_HOME/cx; else [ -n "${HOME-}" ] || cx_fail arguments 'set HOME or --prefix'; cx_prefix=$HOME/.local/share/cx; fi
fi
case $cx_prefix in /*) :;; *) cx_fail arguments 'installation prefix must be absolute';; esac
cx_cr=$(printf '\r') cx_tab=$(printf '\t')
cx_nl='
'
case $cx_prefix in /|*"$cx_cr"*|*"$cx_tab"*|*"$cx_nl"*|*:*) cx_fail arguments 'invalid installation prefix';; esac
if [ -e "$cx_prefix" ] && [ ! -f "$cx_prefix/state/owner" ]; then
    [ -z "$(find "$cx_prefix" -mindepth 1 -maxdepth 1 -print -quit)" ] || cx_fail managed 'the existing prefix is not owned by this installer'
fi
mkdir -p -- "$cx_prefix"
cx_prefix=$(CDPATH= cd -P -- "$cx_prefix" && pwd)
for cx_dir in state toolchains targets bin libexec .stage; do
    [ ! -L "$cx_prefix/$cx_dir" ] || cx_fail integrity 'managed installation directory is linked'
    mkdir -p -- "$cx_prefix/$cx_dir"
done
if [ -e "$cx_prefix/state/owner" ]; then [ "$(cat "$cx_prefix/state/owner")" = cx-user-install/1 ] || cx_fail managed 'another installer owns this prefix'; fi
mkdir -- "$cx_prefix/.install-lock" 2>/dev/null || cx_fail busy 'another installation is running; no active version was changed'
cx_locked=true
cx_stage=$(mktemp -d "$cx_prefix/.stage/install.XXXXXX")
printf '%s\n' cx-user-install/1 > "$cx_prefix/state/owner"
mkdir -p -- "$cx_prefix/state/versions"
cx_read_active
if [ "$cx_action" = rollback ]; then
    [ -n "$cx_previous" ] || cx_fail rollback 'no previous SDK is installed'
    cx_candidate=$cx_previous cx_meta=$cx_prefix/state/versions/$cx_previous
    IFS= read -r cx_pin < "$cx_meta/record.sha256"
    cx_read_record "$cx_meta" "$cx_pin"
    cx_verify_tree "$cx_prefix/toolchains/$cx_candidate"
    CX_SDK_STORE=$cx_prefix/toolchains "$cx_prefix/toolchains/$cx_candidate/bin/cx" toolchain verify "$cx_prefix/toolchains/$cx_candidate" --sha256 "$cx_candidate" --json > "$cx_stage/verify.json" 2> "$cx_stage/verify.err" || cx_fail integrity 'previous SDK verification failed'
    cx_activate "$cx_candidate"
    cx_result; exit 0
fi
if [ "$cx_action" = uninstall ]; then
    rm -f -- "$cx_prefix/state/active" "$cx_prefix/state/previous"
    if [ -f "$cx_prefix/state/selector.sha256" ]; then
        IFS= read -r cx_selector_sha < "$cx_prefix/state/selector.sha256" || [ -n "$cx_selector_sha" ]
        for cx_selector in cx cxc; do
            if [ -f "$cx_prefix/bin/$cx_selector" ] && [ "$(cx_hash "$cx_prefix/bin/$cx_selector")" = "$cx_selector_sha" ]; then rm -f -- "$cx_prefix/bin/$cx_selector"; fi
        done
    fi
    if [ -f "$cx_prefix/state/profile" ]; then
        IFS= read -r cx_profile < "$cx_prefix/state/profile"
        IFS= read -r cx_after < "$cx_prefix/state/profile.sha256" || [ -n "$cx_after" ]
        if [ -f "$cx_profile" ] && [ "$(cx_hash "$cx_profile")" = "$cx_after" ]; then cp -- "$cx_prefix/state/profile.before" "$cx_profile"; cx_path_changed=true; fi
    fi
    if $cx_purge; then
        for cx_receipt in "$cx_prefix/state/versions"/*; do
            [ -d "$cx_receipt" ] || continue
            cx_remove=${cx_receipt##*/}; cx_sha_valid "$cx_remove" || cx_fail integrity 'invalid owned SDK directory'
            IFS= read -r cx_pin < "$cx_receipt/record.sha256"
            cx_read_record "$cx_receipt" "$cx_pin"
            cx_verify_tree "$cx_prefix/toolchains/$cx_remove"
            rm -rf -- "$cx_prefix/toolchains/$cx_remove" "$cx_receipt"
        done
    fi
    cx_current= cx_previous= cx_sdk= cx_release= cx_release_channel=
    cx_result; exit 0
fi
[ -n "$cx_from" ] && [ -n "$cx_pin" ] || cx_fail arguments 'local installation requires --from and --record-sha256'
[ -d "$cx_from" ] && [ ! -L "$cx_from" ] || cx_fail integrity 'asset directory is missing or linked'
cx_meta=$(CDPATH= cd -P -- "$cx_from" && pwd)
cx_read_record "$cx_meta" "$cx_pin"
[ -z "$cx_version" ] || [ "$cx_version" = "$cx_release" ] || cx_fail version 'the asset does not match the requested version'
[ -z "$cx_channel" ] || [ "$cx_channel" = "$cx_release_channel" ] || cx_fail channel 'the asset does not match the requested channel'
[ "$(cx_hash "$cx_meta/installer")" = "$cx_script_sha" ] || cx_fail integrity 'installer payload digest mismatch'
cx_verify_tree "$cx_meta/sdk"
printf 'Verifying and installing complete CX %s SDK...\n' "$cx_release" >&2
CX_SDK_STORE=$cx_prefix/toolchains "$cx_meta/sdk/bin/cx" toolchain verify "$cx_meta/sdk" --sha256 "$cx_sdk" --json > "$cx_stage/source-verify.json" 2> "$cx_stage/source-verify.err" || cx_fail probe 'the verified SDK cannot run on this host; no active version was changed'
CX_SDK_STORE=$cx_prefix/toolchains "$cx_meta/sdk/bin/cx" toolchain install "$cx_meta/sdk" --sha256 "$cx_sdk" --json > "$cx_stage/install.json" 2> "$cx_stage/install.err" || cx_fail sdk 'SDK installation failed; no active version was changed'
cx_dest=$cx_prefix/toolchains/$cx_sdk
cx_verify_tree "$cx_dest"
CX_SDK_STORE=$cx_prefix/toolchains "$cx_dest/bin/cx" toolchain verify "$cx_dest" --sha256 "$cx_sdk" --json > "$cx_stage/installed-verify.json" 2> "$cx_stage/installed-verify.err" || cx_fail integrity 'installed SDK verification failed'
(cd "$cx_stage" && "$cx_dest/bin/cx" new smoke && cd smoke && CX_SDK_STORE=$cx_prefix/toolchains "$cx_dest/bin/cx" run --offline -j1) > "$cx_stage/smoke.log" 2>&1 || cx_fail smoke 'offline first project failed; the previous active version was preserved'
cx_smoke=true
mkdir -p -- "$cx_prefix/state/versions/$cx_sdk"
for cx_file in install.cx files.tsv links.tsv paths.bin; do cp -- "$cx_meta/$cx_file" "$cx_prefix/state/versions/$cx_sdk/$cx_file"; done
printf '%s\n' "$cx_pin" > "$cx_prefix/state/versions/$cx_sdk/record.sha256"
for cx_file in smoke.log source-verify.json installed-verify.json; do cp -- "$cx_stage/$cx_file" "$cx_prefix/state/versions/$cx_sdk/$cx_file"; done
cp -- "$cx_meta/installer" "$cx_stage/installer"
chmod 755 "$cx_stage/installer"
mv -f -- "$cx_stage/installer" "$cx_prefix/libexec/install.sh"
cat > "$cx_stage/selector" <<'SELECTOR'
#!/bin/sh
set -eu
case $0 in */*) cx_directory=${0%/*};; *) cx_directory=.;; esac
cx_bin=$(CDPATH= cd -P -- "$cx_directory" && pwd)
cx_root=$(CDPATH= cd -P -- "$cx_bin/.." && pwd)
cx_name=${0##*/}
if [ "$cx_name" = cx ]; then
    case ${1-} in upgrade) shift; exec "$cx_root/libexec/install.sh" --prefix "$cx_root" "$@";;
        uninstall) shift; exec "$cx_root/libexec/install.sh" --prefix "$cx_root" --uninstall "$@";; esac
fi
IFS= read -r cx_id < "$cx_root/state/active"
case $cx_id in *[!0-9a-f]*|'') printf '%s\n' 'cx: invalid active SDK' >&2; exit 1;; esac
[ ${#cx_id} -eq 64 ] || exit 1
export CX_SDK_STORE=$cx_root/toolchains
if [ -z "${CX_TARGET_STORE-}" ]; then export CX_TARGET_STORE=$cx_root/targets; fi
exec "$cx_root/toolchains/$cx_id/bin/$cx_name" "$@"
SELECTOR
chmod 755 "$cx_stage/selector"
for cx_selector in cx cxc; do cp -- "$cx_stage/selector" "$cx_stage/$cx_selector"; mv -f -- "$cx_stage/$cx_selector" "$cx_prefix/bin/$cx_selector"; done
cx_hash "$cx_prefix/bin/cx" > "$cx_prefix/state/selector.sha256"
if ! $cx_no_path; then
    case ${SHELL-/bin/sh} in */sh|*/bash|*/dash) cx_profile=${HOME:?}/.profile;; */zsh) cx_profile=${HOME:?}/.zprofile;; *) cx_profile=;; esac
    if [ -n "$cx_profile" ]; then
        cx_marker="# >>> CX installer $cx_prefix >>>"
        if [ ! -f "$cx_profile" ] || ! grep -Fqx -- "$cx_marker" "$cx_profile"; then
            if [ -f "$cx_profile" ]; then cp -- "$cx_profile" "$cx_prefix/state/profile.before"; else : > "$cx_prefix/state/profile.before"; fi
            # A single-quoted shell word, with embedded quotes escaped without eval.
            cx_quoted=$(printf '%s' "$cx_prefix/bin" | sed "s/'/'\\\\''/g")
            { printf '\n%s\n' "$cx_marker"; printf 'case ":${PATH-}:" in *:'; printf "'%s'" "$cx_quoted"; printf ':*) ;; *) PATH='; printf "'%s'" "$cx_quoted"; printf '${PATH:+:"$PATH"}; export PATH;; esac\n'; printf '%s\n' '# <<< CX installer <<<'; } >> "$cx_profile"
            printf '%s\n' "$cx_profile" > "$cx_prefix/state/profile"
            cx_hash "$cx_profile" > "$cx_prefix/state/profile.sha256"
            cx_path_changed=true
        fi
    fi
fi
cx_activate "$cx_sdk"
cx_result
