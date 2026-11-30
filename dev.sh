
#!/usr/bin/env bash

set -Eeuo pipefail

PROJECT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
cd "$PROJECT_DIR"

echo
echo "================================"
echo "       BrowseOS Developer"
echo "================================"
echo

# Gerekli araçları kontrol et
for cmd in make qemu-system-x86_64 xorriso; do
    if ! command -v "$cmd" >/dev/null 2>&1; then
        echo "[HATA] $cmd bulunamadi."
        exit 1
    fi
done

echo "[1/3] BrowseOS derleniyor..."
make -C kernel

echo
echo "[2/3] ISO oluşturuluyor..."
make all

if [[ ! -f template.iso ]]; then
    echo "[HATA] ISO oluşturulamadı."
    exit 1
fi

echo
echo "[3/3] QEMU UEFI başlatılıyor..."
echo
echo "QEMU penceresini kapatarak çıkabilirsin."
echo

make run-uefi
