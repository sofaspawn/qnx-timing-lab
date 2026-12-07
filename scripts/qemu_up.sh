#!/bin/sh
set -eu
: "${QTL_IMAGE_DIR:?Set QTL_IMAGE_DIR to your configured mkqnximage QEMU image directory}"
cd "$QTL_IMAGE_DIR"
exec mkqnximage --run
