#!/bin/sh
# GitLab shell runners only. No models, Python environments or user engines.
set -eu
runtime=$1
stage=$2
case "$stage" in
    HachiShifterNext-linux-x86_64|HachiShifterNext-windows-x64) ;;
    *) echo 'Unexpected CI destination' >&2; exit 1 ;;
esac
test -d "$stage" && test ! -L "$stage" || exit 1
mkdir "$stage/lang" "$stage/engines" "$stage/licenses"
mkdir "$stage/licenses/hifisampler" "$stage/licenses/openutau"
test -s "$runtime/lang/translations.tsv"
install -m 644 "$runtime/lang/translations.tsv" "$stage/lang/translations.tsv"
cp -R "$runtime/engines/diffsinger" "$stage/engines/diffsinger"
install -m 644 third_party/hifisampler/LICENSE third_party/hifisampler/NOTICE.txt "$stage/licenses/hifisampler/"
install -m 644 third_party/openutau/LICENSE.txt third_party/openutau/NOTICE.md "$stage/licenses/openutau/"
python3 - "$stage" <<'PY'
import json, sys
from pathlib import Path
stage = Path(sys.argv[1])
policy = json.loads(Path('packaging/profiles.json').read_text(encoding='utf-8'))
for rel in policy['required_in_both']:
    if rel.startswith('engines/diffsinger/'):
        path = stage / rel
        if not path.is_file() or not path.stat().st_size:
            raise SystemExit('Missing bridge input: ' + rel)
for path in stage.rglob('*'):
    if path.is_symlink() or path.suffix.lower() in ('.onnx','.pt','.pth','.ckpt','.safetensors'):
        raise SystemExit('Unexpected model or link: ' + str(path))
PY
