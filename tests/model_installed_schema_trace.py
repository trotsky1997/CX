"""Validate the exact documents emitted by the installed C++ model consumer."""
import json
from pathlib import Path
import subprocess
import sys
from jsonschema import Draft202012Validator

binary, contract_path = sys.argv[1:]
row, errors, team, node, escaped = map(json.loads, subprocess.check_output([binary], text=True).splitlines())
assert team["x-cx-validator"] is True
for schema in (team,node,escaped):
    Draft202012Validator.check_schema(schema)
validate = Draft202012Validator(team)
validate.validate(row)
bad = dict(row, seats=0)
assert not validate.is_valid(bad)
# A condition spanning fields is explicitly runtime-only, not falsely encoded
# as an ordinary structural JSON Schema constraint. The C++ unit above also
# rejected this validly shaped record with both 'capacity' and 'order'.
runtime_only=dict(row,seats=1,members=[row["members"][0]]*2,window=[3,1])
validate.validate(runtime_only)
validator=Draft202012Validator(node)
validator.validate({"id":1,"children":[{"id":2}]})
assert not validator.is_valid({"id":1,"children":[{}]})
member=row["members"][0]
validator=Draft202012Validator(escaped); validator.validate({"a/~ b":member,"second":member})
assert not validator.is_valid({"a/~ b":member,"second":dict(member,age=151)})
schema=json.loads(Path(contract_path).read_text())
Draft202012Validator.check_schema(schema); Draft202012Validator(schema).validate(errors)
assert [(item["type"],item["loc"]) for item in errors["errors"]] == [
    ("greater_than_equal",["seats"]),("string_too_short",["members",0,"displayName"]),
    ("int_type",["members",0,"age"]),("missing",["members",1,"displayName"]),
    ("less_than_equal",["members",1,"age"]),("array_size",["window"]),("extra_forbidden",["extra"])]
print("schemas=3 error_contract=1 valid_roundtrip=1 runtime_only=1 errors=7")
