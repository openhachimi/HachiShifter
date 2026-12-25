"""Summarize producer receipts without treating structural coverage as listening.
Read-only inputs; writes one new owned summary JSON.
"""
import argparse
import hashlib
import json
from pathlib import Path


def sha(path):
    h = hashlib.sha256()
    with path.open('rb') as f:
        for block in iter(lambda: f.read(1024 * 1024), b''):
            h.update(block)
    return h.hexdigest()


def main():
    p = argparse.ArgumentParser()
    p.add_argument('root', type=Path)
    p.add_argument('output', type=Path)
    args = p.parse_args()
    deliveries = []
    for mode in ('Recommended_Hybrid', 'Independent_UTAUSelection'):
        directory = args.root / mode
        whole = json.loads((directory / 'generated/multitrack-native-auto-material-verification.json').read_text(encoding='utf-8-sig'))
        audit = json.loads((directory / 'articulation-audit.json').read_text(encoding='utf-8-sig'))
        totals = dict(calibratedBodyNotes=0, unavailableBodyNotes=0, selectedBridges=0,
                      shortVGeometryNotes=audit.get('shortVGeometryNotes'),
                      shortDominantOwnVNotes=audit.get('shortDominantOwnVNotes'),
                      selectedArticulationShortfall=0, chainRejectedByArticulation=0,
                      slopeLimitedNotes=0, activeCurves=0,
                      maximumTrendPreservationErrorCents=0., maximumOutsideGlideErrorCents=0.)
        uncovered, per_track = [], []
        for file in sorted((directory / 'generated/tracks').glob('*/st1-native-auto-material-verification.json')):
            report = json.loads(file.read_text(encoding='utf-8-sig'))
            if not report.get('success'):
                raise SystemExit('Lane not successful: ' + str(file))
            v = report['variants'][1]
            proof = v['verification']
            prep = v['preparation']
            connection = v['connections']
            for key in ('calibratedBodyNotes', 'unavailableBodyNotes', 'slopeLimitedNotes'):
                totals[key] += prep.get(key, 0)
            for key in ('selectedBridges', 'selectedArticulationShortfall', 'chainRejectedByArticulation'):
                totals[key] += report.get(key, 0)
            totals['activeCurves'] += connection.get('activeCurves', 0)
            totals['maximumTrendPreservationErrorCents'] = max(totals['maximumTrendPreservationErrorCents'],
                                                               proof.get('maximumTrendPreservationErrorCents', 0),
                                                               prep.get('maximumTrendPreservationErrorCents', 0))
            totals['maximumOutsideGlideErrorCents'] = max(totals['maximumOutsideGlideErrorCents'],
                                                        proof.get('maximumOutsideGlideErrorCents', 0))
            for note in report.get('uncovered', []):
                note = dict(note)
                note['trackIndex'] = report.get('sourceTrackIndex')
                uncovered.append(note)
            per_track.append(dict(trackIndex=report.get('sourceTrackIndex'), scoreNotes=report.get('scoreNotes'),
                                  assignedNotes=report.get('assignedNotes'),
                                  calibrated=prep.get('calibratedBodyNotes', 0), unavailable=prep.get('unavailableBodyNotes', 0),
                                  sourceTrendErrorCents=proof.get('maximumTrendPreservationErrorCents', 0),
                                  report=str(file)))
        project = args.root / ('tt11_240_' + mode + '_CharacterPreserved_MLD5.hjpx')
        deliveries.append(dict(mode=mode, project=str(project), projectSHA256=sha(project),
                               success=whole.get('success'), scoreNotes=whole['scoreNotes'],
                               assignedNotes=whole['assignedNotes'], expectedBreaths=audit.get('expectedBreaths'),
                               remainingUncovered=uncovered, metrics=totals, perTrack=per_track,
                               boundary='Full source pitch trend plus per-note constant vowel-body calibration. '
                                        'Target V/contribution receipts are geometry, not PCM intelligibility or listening acceptance.'))
    result = dict(schema='hachi.character-preserved-delivery.v1', deliveries=deliveries)
    args.output.write_text(json.dumps(result, ensure_ascii=False, indent=2), encoding='utf-8')
    for delivery in deliveries:
        print(delivery['mode'], delivery['assignedNotes'], '/', delivery['scoreNotes'], delivery['metrics'])
    return 0


if __name__ == '__main__':
    raise SystemExit(main())
