#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/../../.."
OUT=tools/hosttest/pca_test/build
mkdir -p "$OUT"
cc -std=c17 -Wall -Wextra -Wno-unused-parameter \
  -DNC_PCA9685_HOST_TEST -Itools/hosttest/hostshim \
  -Ifirmware/components/exdriver/drv_pca9685/include \
  -o "$OUT/pca_test" \
  firmware/components/exdriver/drv_pca9685/nc_pca9685.c \
  tools/hosttest/pca_test/pca_test.c
"$OUT/pca_test"
