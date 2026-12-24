# SPDX-License-Identifier: Apache-2.0
"""Query lock order candidates over compiler-emitted global argument origins."""
import argparse
import json
import subprocess
from pathlib import Path

SOURCE = """global @lockA : i32 = 0
global @lockB : i32 = 0
function @acquire(%p : ptr) -> void [unwind=no] {
  block ^entry:
    return void
}
function @release(%p : ptr) -> void [unwind=no] {
  block ^entry:
    return void
}
function @first(%flag : i32) -> void {
  block ^entry:
    call void @acquire(@lockA)
    branch %flag, ^both, ^one
  block ^both:
    call void @acquire(@lockB)
    call void @release(@lockB)
    call void @release(@lockA)
    return void
  block ^one:
    call void @release(@lockA)
    return void
}
function @second() -> void {
  block ^entry:
    call void @acquire(@lockB)
    call void @acquire(@lockA)
    call void @release(@lockA)
    call void @release(@lockB)
    return void
}
function @exclusive(%flag : i32) -> void {
  block ^entry:
    branch %flag, ^left, ^right
  block ^left:
    call void @acquire(@lockA)
    call void @release(@lockA)
    return void
  block ^right:
    call void @acquire(@lockB)
    call void @release(@lockB)
    return void
}
function @repeat() -> void {
  block ^entry:
    call void @acquire(@lockA)
    call void @acquire(@lockA)
    call void @release(@lockA)
    return void
}
function @unmatched(%flag : i32) -> void {
  block ^entry:
    branch %flag, ^held, ^free
  block ^held:
    call void @acquire(@lockB)
    jump ^end
  block ^free:
    jump ^end
  block ^end:
    call void @release(@lockB)
    return void
}
"""

def output(*args):
    return json.loads(subprocess.check_output([str(arg) for arg in args], text=True))

def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--stage', type=Path, required=True)
    parser.add_argument('--analyzer', type=Path, required=True)
    parser.add_argument('--directory', type=Path, required=True)
    options = parser.parse_args()
    directory = options.directory.resolve()
    directory.mkdir(parents=True, exist_ok=True)
    source_file = directory / 'locks.lowir'
    source_file.write_text(SOURCE, encoding='utf8')
    facts = output(options.stage, 'lowir-facts', '--device', 'cpu', source_file)
    symbols = {func['name']: func['symbol'] for func in facts['functions']}
    facts_file = directory / 'locks.json'
    facts_file.write_text(json.dumps(facts), encoding='utf8')
    query_file = directory / 'query.json'
    query_file.write_text(json.dumps({'kind': 'lockOrder', 'acquireSymbols': [symbols['acquire']],
                                     'releaseSymbols': [symbols['release']]}), encoding='utf8')
    result = output(options.analyzer, 'query', '--facts', facts_file, '--query', query_file, '--json')
    assert len(result['orders']) == 2, result
    assert len(result['cycles']) == 1, result
    assert result['cycles'][0]['classification'] == 'candidate-lock-order-cycle'
    assert result['provesDeadlock'] is False
    assert {edge['function'] for edge in result['orders']} == {'first', 'second'}
    coverage = {row['function']: row for row in result['coverage']}
    assert coverage['first']['paths'] == 2, coverage
    assert coverage['exclusive']['paths'] == 2, coverage
    candidates = result['balanceCandidates']
    assert len(candidates) == 2, candidates
    by_function = {item['function']: item for item in candidates}
    repeated = by_function['repeat']
    assert repeated['classification'] == 'candidate-repeat-acquisition', repeated
    assert repeated['priorInstruction'] < repeated['instruction'], repeated
    unmatched = by_function['unmatched']
    assert unmatched['classification'] == 'candidate-release-without-observed-acquisition', unmatched
    assert unmatched['priorInstruction'] is None and unmatched['priorLine'] is None, unmatched
    assert coverage['unmatched']['paths'] == 2, coverage
    limited = json.loads(query_file.read_text(encoding='utf8'))
    limited['pathLimit'] = 1
    query_file.write_text(json.dumps(limited), encoding='utf8')
    reduced = output(options.analyzer, 'query', '--facts', facts_file, '--query', query_file, '--json')
    assert reduced['status'] == 'partial' and reduced['truncated'], reduced

if __name__ == '__main__':
    main()
