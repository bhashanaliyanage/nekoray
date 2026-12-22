#!/bin/bash
set -e

source libs/env_deploy.sh
source libs/get_source_env.sh
[ "$GOOS" == "windows" ] && [ "$GOARCH" == "amd64" ] && DEST=$DEPLOYMENT/windows64 || true
[ "$GOOS" == "windows" ] && [ "$GOARCH" == "arm64" ] && DEST=$DEPLOYMENT/windows-arm64 || true
[ "$GOOS" == "linux" ] && [ "$GOARCH" == "amd64" ] && DEST=$DEPLOYMENT/linux64 || true
[ "$GOOS" == "linux" ] && [ "$GOARCH" == "arm64" ] && DEST=$DEPLOYMENT/linux-arm64 || true
if [ -z "$DEST" ]; then
  echo "Please set GOOS GOARCH"
  exit 1
fi
rm -rf "$DEST"
mkdir -p "$DEST"

export CGO_ENABLED=0

#### Go: updater ####
pushd go/cmd/updater
[ "$GOOS" == "darwin" ] || go build -o "$DEST" -trimpath -ldflags "-w -s"
[ "$GOOS" == "linux" ] && mv "$DEST/updater" "$DEST/launcher" || true
popd

#### Go: nekobox_core ####
pushd go/cmd/nekobox_core
core_build_args=()
if [ "$GOOS" = linux ]; then
  go mod download github.com/sagernet/sing-tun
  tun_source=$(go list -m -f '{{.Dir}}' github.com/sagernet/sing-tun)
  tun_build_dir=$(mktemp -d)
  trap 'rm -rf -- "$tun_build_dir"' EXIT
  cp -R "$tun_source" "$tun_build_dir/sing-tun"
  chmod -R u+w "$tun_build_dir/sing-tun"
  patch --batch "$tun_build_dir/sing-tun/tun_linux.go" "$SRC_ROOT/libs/patches/sing-tun-resolved.patch"
  cp go.mod go.sum "$tun_build_dir/"
  go mod edit -modfile="$tun_build_dir/go.mod" \
    -replace="github.com/sagernet/sing-tun=$tun_build_dir/sing-tun"
  core_build_args+=("-modfile=$tun_build_dir/go.mod")
fi
go build "${core_build_args[@]}" -mod=readonly -v -o "$DEST" -trimpath -ldflags "-w -s -X github.com/sagernet/sing-box/constant.Version=$SING_BOX_VERSION -X github.com/matsuridayo/libneko/neko_common.Version_neko=$version_standalone" -tags "with_clash_api,with_gvisor,with_quic,with_wireguard,with_utls"
popd
