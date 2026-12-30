#!/bin/bash
# Memasang workflow "Ekstrak ZIP" ke ~/v8 lalu push
set -e
cd ~/v8
git pull --rebase
mkdir -p .github/workflows
cat > .github/workflows/ekstrak-zip.yml <<'YML'
name: Ekstrak ZIP

on:
  push:
    branches: [main]
    paths: ['*.zip']
  workflow_dispatch:

permissions:
  contents: write
  actions: write

concurrency:
  group: ekstrak-zip

jobs:
  ekstrak:
    runs-on: ubuntu-latest
    steps:
      - uses: actions/checkout@v4
        with:
          ref: main

      - name: Ekstrak, commit, lalu build
        env:
          GH_TOKEN: ${{ github.token }}
        run: |
          shopt -s nullglob dotglob
          ZIPS=(*.zip)
          if [ ${#ZIPS[@]} -eq 0 ]; then echo "Tidak ada ZIP"; exit 0; fi
          for Z in "${ZIPS[@]}"; do
            T=$(mktemp -d)
            unzip -q "$Z" -d "$T"
            ISI=("$T"/*)
            SUMBER="$T"
            # ZIP yang dibungkus satu folder: ambil isinya
            if [ ${#ISI[@]} -eq 1 ] && [ -d "${ISI[0]}" ]; then
              case "$(basename "${ISI[0]}")" in
                android|cmake|mods|packaging|scripts|src|tests|.github) ;;
                *) SUMBER="${ISI[0]}" ;;
              esac
            fi
            # token bawaan tidak boleh mengubah workflow
            rm -rf "$SUMBER/.github" "$SUMBER/.git"
            cp -r "$SUMBER/." .
            rm -f "$Z"
          done
          git config user.name "github-actions[bot]"
          git config user.email "41898282+github-actions[bot]@users.noreply.github.com"
          git add -A
          if git diff --cached --quiet; then echo "Tidak ada perubahan"; exit 0; fi
          git commit -m "Ekstrak ZIP: ${ZIPS[*]}"
          git push
          gh workflow run build-apk.yml --ref main
YML
# upload ZIP tidak perlu memicu Build APK langsung
grep -qF "'**.zip'" .github/workflows/build-apk.yml || sed -i "s/^\( *\)- '\*\*\.md'$/&\n\1- '**.zip'/" .github/workflows/build-apk.yml
git add .github/workflows
git commit -m "Tambah workflow Ekstrak ZIP"
git push
