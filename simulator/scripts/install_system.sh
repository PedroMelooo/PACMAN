#!/usr/bin/env bash
set -euo pipefail
sudo apt-get update
sudo apt-get install -y build-essential gcc-12 g++-12 git cmake ninja-build \
  python3 python3-dev python3-venv swig libsctp-dev lksctp-tools \
  libpcre2-dev libsqlite3-dev libeigen3-dev libboost-all-dev \
  autoconf automake libtool bison flex pkg-config tmux rsync
