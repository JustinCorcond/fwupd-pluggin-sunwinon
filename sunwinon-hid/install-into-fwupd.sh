#!/usr/bin/env bash
set -euo pipefail

# 安装到相邻的 fwupd 源码树的 plugins 目录，并在其 plugins/meson.build 中注册本插件。
# 需从本插件目录运行：用户当前工作目录应为本工程目录，且 ../fwupd 可访问。

PLUGIN_NAME="sunwinon-hid"
SCRIPT_DIR="$(pwd)"
SCRIPT_NAME="$(basename "$0")"
FWUPD_DIR="../fwupd"
PLUGINS_DIR="$FWUPD_DIR/plugins"
DEST_DIR="$PLUGINS_DIR/$PLUGIN_NAME"
MESON_FILE="$PLUGINS_DIR/meson.build"

info() { printf "[INFO] %s\n" "$*"; }
warn() { printf "[WARN] %s\n" "$*"; }
err()  { printf "[ERROR] %s\n" "$*" 1>&2; }

# 1) 前置检查
if [[ ! -d "$FWUPD_DIR" ]]; then
  err "未找到 ../fwupd 目录，请确认父目录下存在 fwupd 源码树。"
  exit 1
fi

if [[ ! -d "$PLUGINS_DIR" ]]; then
  err "未找到 $PLUGINS_DIR，目标 fwupd 结构异常。"
  exit 1
fi

if [[ ! -f "$MESON_FILE" ]]; then
  err "未找到 $MESON_FILE，无法注册插件。"
  exit 1
fi

# 2) 复制当前目录到 fwupd/plugins/sunwinon-hid
info "复制插件目录到 $DEST_DIR"
mkdir -p "$DEST_DIR"
if command -v rsync >/dev/null 2>&1; then
  rsync -a --delete \
    --exclude ".git" \
    --exclude ".idea" \
    --exclude ".vscode" \
    --exclude "build" \
    --exclude "*.o" \
    --exclude "*.a" \
    --exclude "*.so" \
    --exclude "*.swp" \
    --exclude "$SCRIPT_NAME" \
    "$SCRIPT_DIR"/ "$DEST_DIR"/
else
  warn "未找到 rsync，使用 tar 进行复制并排除安装脚本等文件"
  (
    cd "$SCRIPT_DIR"
    tar \
      --exclude=".git" \
      --exclude=".idea" \
      --exclude=".vscode" \
      --exclude="build" \
      --exclude="*.o" \
      --exclude="*.a" \
      --exclude="*.so" \
      --exclude="*.swp" \
      --exclude="$SCRIPT_NAME" \
      -cf - .
  ) | (
    cd "$DEST_DIR"
    tar -xf -
  )
fi

# 3) 在 plugins/meson.build 中添加 `'sunwinon-hid': false,`
if grep -q "^[[:space:]]*'${PLUGIN_NAME}'[[:space:]]*:" "$MESON_FILE"; then
  info "meson.build 已包含 '${PLUGIN_NAME}'，跳过添加。"
else
  info "在 meson.build 的 plugins 字典中添加 '${PLUGIN_NAME}': false,"
  tmp_file="${MESON_FILE}.tmp$$"
  cp "$MESON_FILE" "${MESON_FILE}.bak"
  awk -v key="$PLUGIN_NAME" '
    BEGIN { inplug=0; exists=0 }
    {
      if (inplug==0 && $0 ~ /^plugins[[:space:]]*=[[:space:]]*\{/){
        inplug=1
        print
        next
      }
      if (inplug==1){
        if ($0 ~ "'\''" key "'\''[[:space:]]*:[[:space:]]*false,") { exists=1 }
        if ($0 ~ /^\}/){
          if (exists==0) print "  '\''" key "'\'': false,"
          inplug=0
          exists=0
        }
      }
      print
    }
  ' "$MESON_FILE" > "$tmp_file"
  mv "$tmp_file" "$MESON_FILE"
fi

info "完成。现在可在 fwupd 仓库中构建带有 ${PLUGIN_NAME} 插件的版本。"
