# SPDX-License-Identifier: Apache-2.0
"""Real packaged SDK optional facts through actual CXC and CX consumers."""
import argparse
import json
from pathlib import Path
import subprocess
from tempfile import TemporaryDirectory


def run(command):
    result = subprocess.run([str(arg) for arg in command], text=True,
                            capture_output=True, timeout=120)
    assert result.returncode == 0, result.stderr + result.stdout
    return result.stdout


def analyzer_query(exe, doc, text, report, row, directory):
    # Analyzer consumes ordinary compiler type observations; it does not
    # implement the optional-value-access diagnostic itself.
    if row.get('extent') == 'byte-range':
        offset = row['range']['beginByte']
    else:
        offset = sum(len(line) for line in text.splitlines(keepends=True)[:row['line']-1]) + row['column']-1
    expected_id = row['computed']
    types = {t['id']: t for t in report['types']}
    assert expected_id in types
    request = {
        'format': 'cx-analyzer-request/1', 'snapshot': 4,
        'documents': [{'source': str(doc), 'text': text, 'version': 1}],
        'reports': [{'material': 'actual-sdk-optional-cxc', 'report': report}],
        'query': {'kind': 'type', 'source': str(doc), 'offset': offset, 'version': 1, 'snapshot': 4},
    }
    request_path = directory/'analyzer-request.json'
    def query():
        request_path.write_text(json.dumps(request), encoding='utf-8')
        return json.loads(run([exe, 'query', '--from', request_path, '--root', directory, '--json']))
    result = query()
    assert result['status'] in ('available', 'multiple-observations'), result
    assert any(o.get('computed') and o['computed']['reportTypeId'] == expected_id
               and o['computed']['provider'] == 'cxc'
               and o['computed']['spelling'] == types[expected_id]['spelling']
               and o['provenance']['material'] == 'actual-sdk-optional-cxc'
               and o['provenance']['format'] == 'cxc.editor-facts.v1'
               for o in result['observations']), result
    assert result['typeCompatibilityInferred'] is False
    request['query']['version'] = 2
    assert query()['status'] == 'stale'
    capabilities = json.loads(run([exe, 'capabilities', '--json']))
    assert capabilities['fullCppChecker'] is False


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--cxc', required=True, type=Path)
    parser.add_argument('--cxlint', required=True, type=Path)
    parser.add_argument('--cxanalyzer', type=Path,
                        help='Optional independent analyzer typed-observation query')
    parser.add_argument('--cxx-include', required=True, type=Path)
    parser.add_argument('--target-include', required=True, type=Path)
    parser.add_argument('--include', action='append', default=[], type=Path)
    args = parser.parse_args()
    if not (args.cxx_include/'optional').is_file():
        parser.error('actual SDK <optional> required')
    if not (args.target_include/'bits/c++config.h').is_file():
        parser.error('actual target SDK c++config.h required')
    text = ('#include <optional>\n'
            'namespace foreign { template<class T> struct optional { T value() const; }; }\n'
            'int empty() { return std::optional<int>{}.value(); }\n'
            'int null_value() { return std::optional<int>{std::nullopt}.value(); }\n'
            'int engaged() { return std::optional<int>{42}.value(); }\n'
            'int other() { return foreign::optional<int>{}.value(); }\n'
            'int unknown(std::optional<int>& value) { return value.value(); }\n')
    with TemporaryDirectory() as tmp:
        d = Path(tmp)
        source = d/'optional-sdk.cpp'
        facts = d/'facts.json'
        source.write_text(text, encoding='ascii')
        # Explicit POSIX feature profile; not a claim about default Linux
        # SDK configuration. No optional access in this fixture executes.
        native = run([args.cxc.resolve(), "emit", "editor-facts", '--backend=native', '--compile-device=cpu',
                      '--target=linux', '-std=c++29', '-D_POSIX_C_SOURCE=200809L',
                      '-I'+str(args.cxx_include.resolve()), '-I'+str(args.target_include.resolve()),
                      *('-I'+str(p.resolve()) for p in args.include),
                      source])
        facts.write_text(native, encoding='utf-8')  # unmodified actual report
        report = json.loads(native)
        assert report['format'] == 'cxc.editor-facts.v1'
        expected = {text.index('.value()', text.index('int '+name+'('))+1
                    for name in ('empty', 'null_value')}
        proven = []
        observations = []
        for entry in report['observations']:
            access = entry.get('optionalValueAccess', {})
            if access.get('state') == 'disengaged-temporary':
                member = access['member']
                assert member['extent'] == 'byte-range'
                extent = member['range']
                assert Path(extent['file']).resolve() == source.resolve()
                start, end = extent['beginByte'], extent['endByte']
                assert end-start == 5 and text[start:end] == 'value'
                proven.append(start)
                observations.append(entry)
        assert len(proven) == 2 and set(proven) == expected, proven
        result = json.loads(run([args.cxlint.resolve(), '--json', '--checks', 'cx.optional.unchecked-value',
                                 '--typed-facts', facts, '--typed-facts-format', 'cxc', source]))
        assert not result['diagnostics'], result
        findings = result['findings']
        assert len(findings) == 2 and {f['offset'] for f in findings} == expected, findings
        assert all(f['length'] == 5 and 'edit' not in f for f in findings), findings
        print('actual SDK CXC/CXLINT exact byte findings:', sorted(expected))
        if args.cxanalyzer:
            row = next((entry for entry in observations if entry.get('computed') is not None), None)
            assert row is not None, 'actual CXC optional observation lacks computed type'
            analyzer_query(args.cxanalyzer.resolve(), source, text, report, row, d)
            print('actual CxAnalyzer typed-observation provenance and stale-version gate: PASS')


if __name__ == '__main__':
    main()
