#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Pure harness protocol/comparator checks, not a Native parser execution."""
import json
from s40_native_toml_official_corpus_cli import compare,project,classify,read_json

def tag(kind,value):return {"type":kind,"value":value}

def check():
    native={"x":tag("float-bits","3ff4000000000000"),"zero":tag("float-bits","8000000000000000"),
            "nan":tag("float-bits","fff8000000000000"),"int":tag("integer","-9223372036854775808"),
            "bool":tag("bool","true"),"str":tag("string","a\0b"),
            "type":{"type":tag("string","key"),"value":tag("string","other")}}
    want={"x":tag("float","1.25"),"zero":tag("float","0.0"),"nan":tag("float","+nan"),
          "int":tag("integer","-9223372036854775808"),"bool":tag("bool","true"),
          "str":tag("string","a\0b"),"type":native["type"]}
    assert compare(want,project(native)) is None
    wrong=dict(native);wrong["x"]=tag("float-bits","3ff4000000000001")
    assert compare(want,project(wrong))["path"]==["x"]
    assert compare(tag("integer","42"),tag("float","42"))["reason"]=="type"
    assert compare(tag("datetime","1979-05-27T07:32:00Z"),tag("datetime","1979-05-27 00:32:00-07:00")) is None
    assert compare(tag("datetime-local","2000-02-29T00:00:00.123456789"),tag("datetime-local","2000-02-29t00:00:00.12345678912")) is None
    assert compare(tag("time-local","01:02:03.123456789"),tag("time-local","01:02:03.123456788"))["reason"]=="typed value"
    assert compare([tag("string","a")],[tag("string","b")])["path"]==[0]
    for data in (b'{"x":1,"x":2}',b'{"n":NaN}'):
        try:read_json(data)
        except ValueError:pass
        else:raise AssertionError("malformed JSON accepted")
    try:project(tag("float-bits","1"))
    except ValueError:pass
    else:raise AssertionError("malformed native bits accepted")
    def diag(status,code,scalar=0):
        return json.dumps({"schema":"cx.native-toml-decode-error.v1","status":status,"code":code,
            "byte":0,"line":1,"column":1,"scalar":scalar,"lexical":0,
            "hasRelated":False,"relatedByte":0,"relatedLine":1,"relatedColumn":1}).encode()
    assert classify(False,2,b"",diag("invalid",2),None,0)["outcome"]=="invalid-pass"
    assert classify(True,2,b"",diag("invalid",2),{},0)["outcome"]=="valid-refused"
    assert classify(False,3,b"",diag("unsupported",10,2),None,0)["outcome"]=="unsupported"
    assert classify(False,4,b"",diag("resource",11),None,0)["outcome"]=="resource-limit"
    assert classify(False,2,b"",diag("invalid",10,2),None,0)["outcome"]=="decoder-protocol-failure"
    assert classify(False,5,b"partial",diag("transport",0),None,0)["outcome"]=="transport-failure"
    assert classify(False,-11,b"",b"",None,0)["outcome"]=="decoder-execution-failure"
    assert classify(False,0,b"{}",b"",None,0)["outcome"]=="invalid-accepted"
    assert classify(True,0,json.dumps(native).encode(),b"",want,0)["outcome"]=="valid-pass"
    print("ACTUAL_TOML_HARNESS_PROTOCOL_CHECKS_PASS")
if __name__=="__main__":check()
