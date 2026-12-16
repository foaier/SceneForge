import hashlib
import json
from pathlib import Path
import re
import shutil
import subprocess

root = Path(__file__).resolve().parents[2]
evidence = root / 'app/build/rfc008-evidence'
saved = root / 'specs/008-rights-privacy-compliance/evidence'
saved.mkdir(parents=True, exist_ok=True)

specification = (root / 'specs/008-rights-privacy-compliance/spec.md').read_text(encoding='utf-8')
requirements = set(re.findall(r'\*\*(REQ-[A-Z-]+-\d+)\*\*', specification))
scenarios = set(re.findall(r'\*\*(AC-TRUST-\d+)\*\*', specification))
acceptance = (root / 'specs/008-rights-privacy-compliance/acceptance.md').read_text(encoding='utf-8')
covered = {'AC-TRUST-' + row for row in re.findall(r'^\| (\d{3}) \|', acceptance, re.M)}
if len(requirements) != 57 or len(scenarios) != 41 or scenarios - covered:
    raise RuntimeError('Specification counts or acceptance traceability changed')

def require_qt_pass(path):
    body = path.read_text(encoding='utf-8-sig', errors='replace')
    totals = re.findall(r'Totals: (\d+) passed, (\d+) failed, (\d+) skipped', body)
    if not totals or totals[-1][1:] != ('0', '0'):
        raise RuntimeError(f'Acceptance log did not pass: {path}')
    return int(totals[-1][0])

ui_passed = require_qt_pass(evidence / 'ui-complete-rerun.txt')
portable_counts = {name: require_qt_pass(evidence / 'portable-release' / f'{name}.txt')
                   for name in ('tst_trustrights', 'tst_privacyrecords', 'tst_trustrisk',
                                'tst_projectpackage', 'tst_sequenceexport')}
core_body = (evidence / 'core-complete-rerun.txt').read_text(encoding='utf-8-sig', errors='replace')
if '100% tests passed, 0 tests failed out of 157' not in core_body:
    retry = (evidence / 'core-timeout-isolated.txt').read_text(encoding='utf-8-sig', errors='replace')
    if ('99% tests passed, 1 tests failed out of 157' not in core_body
            or '22 - SequenceEngineVideoTests (Timeout)' not in core_body
            or '100% tests passed, 0 tests failed out of 1' not in retry):
        raise RuntimeError('Core regression or isolated timeout rerun did not pass')
workflow = (evidence / 'portable-workflows-release.txt').read_text(encoding='utf-8-sig', errors='replace')
if 'passed with a system-only PATH' not in workflow:
    raise RuntimeError('Portable workflow completion was not confirmed')
progress_log = (evidence / 'progress-lock-regression.txt').read_text(encoding='utf-8-sig', errors='replace')
if '100% tests passed, 0 tests failed out of 1' not in progress_log:
    raise RuntimeError('Windows progress-file locking regression did not pass')
audit = json.loads((evidence / 'portable-runtime-audit-release.json').read_text(encoding='utf-8-sig'))
if audit.get('unresolved') or audit.get('scope') != 'bundle':
    raise RuntimeError('Complete private-runtime audit was not confirmed')
bundle = root / 'app/build/rfc008-portable-final'
manifest = json.loads((bundle / 'package-manifest.json').read_text(encoding='utf-8-sig'))
for entry in manifest['files']:
    file = (bundle / entry['path']).resolve()
    if not file.is_relative_to(bundle.resolve()) or hashlib.file_digest(file.open('rb'), 'sha256').hexdigest() != entry['sha256']:
        raise RuntimeError(f'Packaged file changed: {entry["path"]}')
def digest(path):
    return hashlib.file_digest(path.open('rb'), 'sha256').hexdigest()
def git(*args):
    return subprocess.check_output(['git', *args], cwd=root, text=True, encoding='utf-8').strip()
files = set(git('diff', '--name-only', '--', 'app').splitlines())
files.update(git('ls-files', '--others', '--exclude-standard', '--', 'app').splitlines())
sources = [{'path': name, 'sha256': digest(root / name)} for name in sorted(files) if (root / name).is_file()]
shutil.copy2(bundle / 'package-manifest.json', evidence / 'portable-package-manifest.json')
logs = []
for name in ['ctest-core-final.txt', 'project-ui-full.txt', 'affected-final.txt', 'compatibility-regression.txt',
             'package-report-final.txt', 'sequenceexport-final.txt', 'sequenceexport-latest.txt', 'native-trust-100.txt', 'native-trust-150.txt',
             'service-disclosure-final.txt', 'labels-ai-final.txt', 'final-ui-affected.txt',
             'final-core-affected.txt', 'final-link.txt', 'final-product-build.txt', 'install-check.txt', 'independent-file-readbacks.json', 'core-complete-rerun.txt', 'ui-complete-rerun.txt',
             'portable-deploy-final.txt', 'portable-runtime-audit-final.txt', 'portable-runtime-audit-final.json',
             'portable-workflows.txt', 'portable-workflows-retest.txt', 'portable-workflows-relocated.txt', 'portable-workflows-complete.txt', 'portable-workflows-verified.txt', 'portable-workflows-release.txt', 'progress-fix-build.txt',
             'progress-lock-regression.txt', 'private-runtime-build.txt',
             'portable-runtime-audit-complete.txt', 'portable-runtime-audit-complete.json', 'portable-runtime-audit-release.json', 'portable-runtime-audit-release.txt',
             'portable-diagnostic-runner.txt', 'product-relocation-build.txt', 'portable-offscreen-audit.txt',
             'portable-offscreen-audit.json', 'nvda-verification.json', 'native-screenreader.txt', 'native-screenreader-final.txt', 'native-expanded-without-reader.txt',
             'harness-build-final.txt', 'completion-all-build.txt', 'core-timeout-isolated.txt', 'nvda-installer-signature.json',
             'portable-runtime-audit.txt', 'portable-runtime-audit-candidate2.txt', 'portable-package-manifest.json']:
    path = evidence / name
    if not path.exists():
        continue
    shutil.copy2(path, saved / name)
    text = path.read_text(encoding='utf-8-sig', errors='replace')
    logs.append({'path': str((saved / name).relative_to(root)).replace('\\','/'),
                 'sha256': digest(path), 'summary': re.findall(r'Totals:.*|\d+% tests passed.*|Total Test time.*', text)})
for path in sorted([p for name in ('portable-final', 'portable-retest', 'portable-relocated', 'portable-complete', 'portable-verified', 'portable-release')
                    for p in (evidence / name).glob('*')]):
    if path.is_file():
        target = saved / path.parent.name / path.name
        target.parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(path, target)
        body = path.read_text(encoding='utf-8-sig', errors='replace')
        logs.append({'path': str(target.relative_to(root)).replace('\\', '/'), 'sha256': digest(path),
                     'summary': re.findall(r'Totals:.*', body)})
artifacts = []
for path in sorted([*(evidence / 'media').glob('*'),
                     root / 'app/build/rfc008-portable-final/package-manifest.json']):
    if path.is_file():
        artifacts.append({'path': str(path.relative_to(root)).replace('\\','/'), 'sha256': digest(path), 'bytes': path.stat().st_size})
receipt = {'date': '2026-12-15', 'timezone': 'Asia/Shanghai', 'gitHead': git('rev-parse','HEAD'),
           'engineeringAcceptance': 'passed', 'requirements': 57, 'acceptanceScenarios': 41,
           'latestResults': {'fullUiPassed': ui_passed, 'portableUi': portable_counts,
                             'coreCases': 157, 'coreFullRunTimeouts': 1, 'isolatedTimeoutRerun': 'passed',
                             'packagedFilesVerified': len(manifest['files'])},
           'workingTree': 'Uncommitted combined RFC-007 and RFC-008 changes; no reset, merge or publication.',
           'environment': 'Windows 11, Qt 6.11.2, MinGW 13.1, Release, full media dependencies',
           'sources': sources, 'logs': logs, 'artifacts': artifacts,
           'documentation': [{'path': str(p.relative_to(root)).replace('\\','/'), 'sha256': digest(p)}
                             for p in sorted([*(root / 'specs/008-rights-privacy-compliance').glob('*.md'),
                                              *saved.glob('before-completion-*.md'),
                                              saved / 'before-completion-validation-receipt.json', root / 'specs/README.md'])],
           'historicalFailures': [
               {'suite':'portable-verified/tst_sequenceexport.txt','test':'test_exportProvenanceIncludesUsedVisualImage',
                'cause':'Windows reader briefly prevented QSaveFile replacement of progress.json. Atomic progress publication now retries bounded rename conflicts; deterministic transient/persistent lock tests and fresh actual media exports verify the fix.'},
               {'suite':'portable-workflows-relocated.txt','test':'prior portable startup attempts',
                'cause':'Validation bundle needed qoffscreen; real app needed its QML resource prefix under /qt/qml. Earlier startup observations were invalidated and the fixed main is tested again. The probe worker also required its own Qt/compiler DLLs; the audit now checks each executable directory separately.'},
               {'suite':'core-complete-rerun.txt','test':'SequenceEngineVideoTests','cause':'179.84-second test timeout during concurrent core/UI/deployment verification; isolated rerun recorded separately.'},
               {'suite':'portable-runtime-audit.txt','test':'unused SQL plugins','cause':'Qt deployment included unrelated SQL clients; bundle now selects SQLite only.'},
               {'suite':'native-screenreader.txt','test':'WindowsTrustAccessibility','cause':'First Escape may close an IME composition or combo popup; native test now closes the popup before asserting dialog closure.'},
               {'suite':'ctest-core-final.txt','test':'DialogueMediaLinkTests','cause':'Legacy schema did not contain subtitle_tracks; report collector now checks available tables.'},
               {'suite':'project-ui-full.txt','test':'ProjectWorkflow::test_aiServicesUseSeparateTextImageAndVideoDefaults','cause':'Test searched popup object instead of contentItem for dynamic Repeater fields.'}],
           'externalConditions': {'realNarratorOrNvda': 'attempted_native_workflow_passed_target_speech_not_verified', 'windowsDisplaySettingChanged': 'not_performed',
                                  'realServiceTermsAndDeletion': 'no_configured_external_service_terms_remain_unknown', 'completeInstaller': 'portable_engineering_bundle_tested_not_public_distribution',
                                  'gb45438Certification': 'not_claimed', 'platformPublicationApproval': 'not_claimed',
                                  'scope': 'Supplemental deployment, legal and human experience checks are distinct from the 41 RFC-008 software acceptance scenarios.'}}
(root / 'specs/008-rights-privacy-compliance/validation-receipt.json').write_text(json.dumps(receipt, ensure_ascii=False, indent=2)+'\n', encoding='utf-8')
print(json.dumps({'sources':len(sources), 'logs':len(logs), 'artifacts':len(artifacts)}))
