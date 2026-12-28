# Build and test environment for GrandOrgue on Linux (x86_64 or arm64).
#
# The image holds only the toolchain and the libraries. The source tree is
# mounted at run time, so nothing has to be installed on the host apart from
# podman (or docker) and git. The packages come from the same
# prepare-debian-based.sh that the GitHub "tests" job runs, so a local build
# sees the same dependencies as CI.
#
# Usage, from the repository root:
#
#   git submodule update --init --recursive
#
#   podman build -t grandorgue-build \
#     -f build-scripts/for-container/Dockerfile build-scripts
#
#   podman run --rm --userns=keep-id -v "$PWD":/src grandorgue-build \
#     build-scripts/for-linux/build-for-tests.sh
#
#   podman run --rm --userns=keep-id -v "$PWD":/src grandorgue-build \
#     build-scripts/for-linux/do-tests.sh functional
#
# The build context is build-scripts/, not the repository root, so the
# submodules and old build trees are not sent to the image builder.
# --userns=keep-id runs the build under the host user's uid, so the files in
# build/ stay owned by that user. With docker use --user "$(id -u):$(id -g)"
# instead.
#
# PREPARE_ARGS is passed to prepare-debian-based.sh: "tests" adds gcovr; wx30
# or wx32 pins the wxWidgets version (the default is the newest available).

ARG BASE_IMAGE=docker.io/library/ubuntu:24.04
FROM ${BASE_IMAGE}

ARG PREPARE_ARGS=tests
ARG DEBIAN_FRONTEND=noninteractive

# prepare-debian-based.sh calls sudo and downloads a package with wget
RUN apt-get update \
  && apt-get install -y --no-install-recommends \
    ca-certificates \
    git \
    sudo \
    wget \
  && rm -rf /var/lib/apt/lists/*

# The scripts in for-linux use the ones in the parent directory
COPY apt-get-retry.sh wx-version.bash /opt/grandorgue-prepare/
COPY for-linux/ /opt/grandorgue-prepare/for-linux/

# The script downloads into ./deb, so run it in a throw-away directory
WORKDIR /tmp/grandorgue-prepare
RUN /opt/grandorgue-prepare/for-linux/prepare-debian-based.sh ${PREPARE_ARGS} \
  && rm -rf /tmp/grandorgue-prepare /var/lib/apt/lists/*

WORKDIR /src
