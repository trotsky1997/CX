# Provider summaries and local export

`cx catalog provider-summary --catalog local-view.json` groups loaded matching
records by their canonical provider and registry identity. Missing coordinates
remain null. `--provider`, `--registry`, `--name`, `--version`, `--id` and `--query`
filter the ordinary record selection before aggregation. Version spellings and
structured variants are retained. Explicit material declarations distinguish
available, unavailable and unknown; missing declarations are not converted into
an unavailable or consumable material. Source/snapshot coverage accompanies the
summary. A `--request` may set `maxRecords`; exceeding that bound returns a failed
report, rather than a success summary of a partial prefix.

`cx catalog local-export --catalog local-view.json --format csv --out selected.csv`
writes the actual CSV projection. JSONL is also available; a `.csv` output suffix
selects CSV when no format was supplied. `--json` changes stdout to the owning
report while the explicit output file still receives CSV/JSONL text. Without
`--json`, stdout receives that text too.

Columns are provider, registry, native record ID, version and declared platform
availability. CSV uses the shared Core CSV writer. The ordinary query limit
selects records; the JSON report retains total/returned/limited status and source
coverage. `maxRecords` and `maxOutputBytes` in an explicit request are hard output
bounds, with errors instead of partial output files. No material is downloaded,
executed or granted a new consumption permission by either command.

`cx catalog complete Al --catalog local-view.json --limit 20` returns observed
package names whose prefix matches `Al` (ASCII case-insensitive). Each completion
retains the native record ID and full provider, registry, version, revision and
variant identity. Versions and variants remain separate choices; completion does
not select an alternative or mark metadata as a consumable package. The normal
`--provider`, `--registry`, `--version`, `--name` and `--id` selectors still apply.
Display ordering is deterministic and does not rank versions across providers.
The report includes source/snapshot coverage and a truncation flag. Explicit
`maxRecords` and `maxItems` in `--request` bound the work and result size.
