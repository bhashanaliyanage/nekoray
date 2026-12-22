#!/bin/bash
set -e

source libs/env_deploy.sh
ENV_NEKORAY=1
source libs/get_source_env.sh
pushd ..

####

if [ ! -d "sing-box" ]; then
  git clone --no-checkout https://github.com/SagerNet/sing-box.git
fi
pushd sing-box
if ! git cat-file -e "$COMMIT_SING_BOX^{commit}" 2>/dev/null; then
  git fetch https://github.com/SagerNet/sing-box.git "$COMMIT_SING_BOX"
fi
git checkout --detach "$COMMIT_SING_BOX"
patch="$SRC_ROOT/libs/patches/sing-box-$SING_BOX_VERSION.patch"
if ! git apply --reverse --check "$patch" 2>/dev/null; then
  git apply "$patch"
fi
popd

####

if [ ! -d "libneko" ]; then
  git clone --no-checkout https://github.com/MatsuriDayo/libneko.git
fi
pushd libneko
git checkout "$COMMIT_LIBNEKO"

popd

####

popd
