#!/usr/bin/env bash
# A release of the version in src/include/lxa_version.h (doc/releasing.md):
#
#   tools/release.sh check                     is everything ready?  Changes nothing.
#   tools/release.sh build DIR                 the source archive of HEAD and its checksum, into DIR
#   tools/release.sh publish [--dry-run] DIR   both, and after a "yes" the tag and the release on GitHub
#
# publish stops at the first error.  Run again, it goes on where it stopped: it looks what is
# there, here and on GitHub.  --dry-run prints the commands instead of running them.
set -euo pipefail

die() { echo "release: $*" >&2; exit 1; }
usage() { sed -n '2,9s/^# \{0,1\}//p' "$0"; exit 2; }

root=$(cd "$(dirname "$0")/.." && pwd)
cd "$root"
[ "$(git rev-parse --show-toplevel 2>/dev/null)" = "$(pwd -P)" ] || die "$root is not a git checkout"

head=$(git rev-parse HEAD)
version=$(git show "$head:src/include/lxa_version.h" |
          sed -n 's/^#define[[:space:]]*LXA_VERSION_STRING[[:space:]]*"\([0-9]*\.[0-9]*\.[0-9]*\)".*/\1/p')
[ -n "$version" ] || die "no version x.y.z in src/include/lxa_version.h"
tag=v$version
name=lxa-$version
notes=doc/releases/$version.md

# -- what is there already -----------------------------------------------------

# what `git ls-remote` says about origin's main and the tag, in one question
ask_origin() {
    remote=$(git ls-remote origin refs/heads/main "refs/tags/$tag" "refs/tags/$tag^{}") || die "origin does not answer"
    remote_main=$(awk '$2 == "refs/heads/main" {print $1}' <<< "$remote")
    remote_tag=$(awk -v t="refs/tags/$tag" '$2 == t {print $1}' <<< "$remote")
    remote_tagged=$(awk -v t="refs/tags/$tag^{}" '$2 == t {print $1}' <<< "$remote")
    local_tag=$(git rev-parse -q --verify "refs/tags/$tag" || true)
}

# -- check ----------------------------------------------------------------------

# the text of a section of CHANGELOG.md, without blank lines
section() { awk -v h="## $1" '/^## / {on = $0 == h; next} on && NF' CHANGELOG.md; }

# check [again]: with "again" the tag may be there, if it is one of HEAD
check() {
    local again=${1:-} bad=0 latest path hits
    ask_origin
    problem() { echo "release: $*" >&2; bad=1; }

    [ -z "$(git status --porcelain)" ] || problem "there are changes that are not committed, or new files (git status)"
    if [ -z "$again" ]; then
        [ -z "$local_tag" ] || problem "the tag $tag exists here"
        [ -z "$remote_tag" ] || problem "the tag $tag exists on GitHub"
    fi
    # once the tag is on GitHub, main may have gone on
    if [ -z "$again" ] || [ -z "$remote_tag" ]; then
        [ "$head" = "$remote_main" ] || problem "HEAD ($head) is not origin's main (${remote_main:-there is none})"
    fi

    [ -z "$(section Unreleased)" ] || problem 'CHANGELOG.md has entries under "Unreleased"'
    [ -n "$(section "$version")" ] || problem "CHANGELOG.md has no section \"## $version\", or an empty one"
    latest=$(sed -n 's/^## \([0-9].*\)/\1/p' CHANGELOG.md | head -n 1)
    [ "$latest" = "$version" ] || problem "the newest version in CHANGELOG.md is ${latest:-missing}, not $version"
    grep -qF "**Version $version**" README.md || problem "README.md, \"Current Status\", does not say **Version $version**"

    if ! git cat-file -e "HEAD:$notes" 2>/dev/null; then
        problem "no release notes: $notes"
    else
        [ -n "$(git show "HEAD:$notes" | tr -d '[:space:]')" ] || problem "$notes is empty"
        hits=$(git grep -nE 'TODO|TBD|FIXME|XXX|\?\?\?|X\.Y\.Z|PLACEHOLDER|lorem ipsum' HEAD -- "$notes" || true)
        [ -z "$hits" ] || problem "a placeholder is left: $hits"
        # links to files of the repository: those of this version, and they exist
        while read -r ref path; do
            [ -n "$ref" ] || continue
            [ "$ref" = "$tag" ] || problem "$notes links to $path of $ref, not of $tag"
            git cat-file -e "HEAD:$path" 2>/dev/null || problem "$notes links to $path, which does not exist"
        done <<< "$(git show "HEAD:$notes" | grep -oE \
                    'https://(github\.com/[^/ ]+/[^/ ]+/(blob|raw|tree)|raw\.githubusercontent\.com/[^/ ]+/[^/ ]+)/[^][)( >"#?]+' |
                    sed -E 's,https://github\.com/[^/]+/[^/]+/[a-z]+/,,; s,https://raw\.githubusercontent\.com/[^/]+/[^/]+/,,; s,/, ,')"
    fi
    [ "$bad" = 0 ] || die "$version is not ready"
    echo "$name: ready ($head)"
}

# -- build ----------------------------------------------------------------------

sha256() { if command -v sha256sum >/dev/null; then sha256sum "$1"; else shasum -a 256 "$1"; fi; }

# The same commit gives the same bytes: the files have its date, the user's git settings do
# not count, and gzip writes neither name nor time.
build() {
    local dir=$1 work
    mkdir -p "$dir"
    dir=$(cd "$dir" && pwd -P)
    case $dir/ in
        "$(pwd -P)"/*) git check-ignore -q "$dir/x" || die "$dir is in the checkout: take a directory outside of it" ;;
    esac
    work=$(mktemp -d "$dir/.release.XXXXXX")
    if ! { git -c tar.umask=0022 -c core.attributesFile=/dev/null -c core.autocrlf=false -c core.eol=lf \
               archive --format=tar --prefix="$name/" -o "$work/$name.tar" "$head" &&
           gzip -n -9 "$work/$name.tar" &&
           (cd "$work" && sha256 "$name.tar.gz" > "$name.tar.gz.sha256") &&
           mv -f "$work/$name.tar.gz" "$work/$name.tar.gz.sha256" "$dir/"; }; then
        die "no archive; what there is of it is in $work"
    fi
    rmdir "$work"
    archive=$dir/$name.tar.gz
    [ -z "$(git status --porcelain)" ] || echo "release: what is not committed is not in the archive" >&2
    echo "$archive ($(($(wc -c < "$archive"))) bytes)"
    cat "$archive.sha256"
}

# -- publish -------------------------------------------------------------------

# runs a command, or prints it with --dry-run
step() {
    printf '+'; printf ' %q' "$@"; echo
    [ -n "$dry" ] || "$@"
}

publish() {
    local dir=$1 url repo answer said
    command -v gh >/dev/null || die "gh (GitHub's command line program) is missing"
    url=$(git config --get remote.origin.url)
    repo=$(sed -nE 's,^(https://|ssh://git@|git@)github\.com[:/]([^/]+/[^/]+)$,\2,p' <<< "$url" | sed 's/\.git$//')
    [ -n "$repo" ] || die "origin ($url) is not on GitHub"
    export GH_PROMPT_DISABLED=1

    check again

    # an earlier run may have come so far
    [ -z "$local_tag" ] || [ "$(git cat-file -t "$local_tag")" = tag ] || die "the tag $tag here has no text: not made by this script"
    [ -z "$local_tag" ] || [ "$(git rev-parse "$tag^{commit}")" = "$head" ] || die "the tag $tag here is of another commit"
    [ -z "$remote_tag" ] || [ "$remote_tagged" = "$head" ] || die "the tag $tag on GitHub is of another commit
(to finish the release of that one: git checkout $tag, then this script)"
    [ -z "$local_tag" ] || [ -z "$remote_tag" ] || [ "$local_tag" = "$remote_tag" ] ||
        die "the tag $tag here is not the one on GitHub"
    if said=$(gh release view "$tag" --repo "$repo" --json isDraft,url --jq '"\(.isDraft) \(.url)"' 2>&1); then
        case $said in
            true*) die "GitHub has a draft of this release, perhaps of a run that failed: ${said#* }
Look at it. To begin again: gh release delete $tag --repo $repo, and then this script" ;;
            *) die "$version is published already: ${said#* }" ;;
        esac
    fi
    case $said in *"release not found"*) ;; *) die "gh does not tell whether the release exists: $said" ;; esac

    build "$dir"

    echo
    echo "This publishes lxa $version in https://github.com/$repo, for everybody to see:"
    echo "  commit   $(git log -1 --format='%h %s' "$head")"
    if [ -n "$remote_tag" ]; then echo "  tag      $tag, on GitHub already"
    elif [ -n "$local_tag" ]; then echo "  tag      $tag, exists here, will be pushed"
    else echo "  tag      $tag, will be made and pushed"; fi
    echo "  notes    $notes"
    echo "  files    $archive"
    echo "           $archive.sha256"
    echo
    if [ -z "$dry" ]; then
        printf 'Publish it? Type "yes": '
        read -r answer || answer=
        [ "$answer" = yes ] || { echo; die "nothing was published"; }
    fi

    [ -n "$local_tag" ] || [ -n "$remote_tag" ] || step git tag -a "$tag" -m "lxa $version" "$head"
    [ -n "$remote_tag" ] || step git push --no-follow-tags origin "refs/tags/$tag:refs/tags/$tag" ||
        die "the tag was not pushed. It exists here; run this again, or take it back: git tag -d $tag"
    step gh release create "$tag" --repo "$repo" --verify-tag --title "lxa $version" --notes-file "$notes" \
         "$archive" "$archive.sha256" ||
        die "the tag is on GitHub, the release is not. Run this again: it goes on from here"
    if [ -n "$dry" ]; then echo "Nothing was published (--dry-run)."; else echo "lxa $version is published."; fi
}

dry=
case ${1:-} in
    check)
        [ $# = 1 ] || usage
        check ;;
    build)
        [ $# = 2 ] || usage
        case $2 in -*|'') usage ;; esac
        build "$2" ;;
    publish)
        shift
        if [ "${1:-}" = --dry-run ]; then dry=yes; shift; fi
        [ $# = 1 ] || usage
        case $1 in -*|'') usage ;; esac
        publish "$1" ;;
    *) usage ;;
esac
