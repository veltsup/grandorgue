#!/bin/bash

# Builds the packages of GrandOrgue, with the VST Orgue plugin, in a container.
# The host needs only podman or docker. It runs the same build-on-linux.sh
# scripts as a build without a container.
#
# $1 - target system: linux or windows
# $2 - optional: "--debug-symbols" to add the files with the debug symbols (.dbg
#   or .pdb), which are needed only for examining crashes. Making the .pdb files
#   takes much longer than all the rest of the Windows build.
#
# Environment variable BUILD_VERSION - optional: the build version in the names
#   of the packages, instead of 0.local
#
# The packages appear in build/linux or build/win64 of the source tree.

set -e

DIR=$(readlink -f "$(dirname "$0")")
SRC_DIR=$(readlink -f "$DIR/../..")

usage() {
	echo "Usage: $0 linux|windows [--debug-symbols]" >&2
	exit 1
}

case "$1" in
linux)
	IMAGE=grandorgue-build
	DOCKERFILE=Dockerfile
	BUILD_SCRIPT=build-scripts/for-linux/build-on-linux.sh
	;;
windows)
	IMAGE=grandorgue-build-win64
	DOCKERFILE=Dockerfile.win64
	BUILD_SCRIPT=build-scripts/for-win64/build-on-linux.sh
	;;
*)
	usage
	;;
esac

case "$2" in
"")
	SPLIT_DEBUG_SYMBOLS=OFF
	;;
--debug-symbols)
	SPLIT_DEBUG_SYMBOLS=ON
	;;
*)
	usage
	;;
esac

if command -v podman >/dev/null; then
	CONTAINER_TOOL=podman
else
	CONTAINER_TOOL=docker
fi

# The image is made once. To renew it after a change of the prepare scripts,
# remove it with "podman rmi" or "docker rmi".
if ! $CONTAINER_TOOL image inspect $IMAGE >/dev/null 2>&1; then
	$CONTAINER_TOOL build -t $IMAGE -f "$DIR/$DOCKERFILE" "$DIR/.."
fi

# The build runs as root, because wine requires it. With rootful docker its
# files would stay owned by root, so they are given to the owner of the sources.
$CONTAINER_TOOL run --rm -v "$SRC_DIR":/src -w /src \
	-e GO_CMAKE_EXTRA_PRMS="-DGO_BUILD_VST_ORGUE=ON -DGO_SPLIT_DEBUG_SYMBOLS=$SPLIT_DEBUG_SYMBOLS" \
	$IMAGE bash -c '
		"$0" "" "$1" "" "" ON
		RESULT=$?
		chown -R --reference=/src /src/build
		exit $RESULT
	' $BUILD_SCRIPT "$BUILD_VERSION"
