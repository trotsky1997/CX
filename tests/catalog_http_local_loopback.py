#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Independent actual CLI publisher -> local CX API loopback fixture, future build."""
import argparse
import http.client
import json
from pathlib import Path
import selectors
import subprocess
from jsonschema import Draft202012Validator

SCHEMA=Path(__file__).resolve().parents[1]/"schema/cx-index-http.schema.json"


def run(cx, server, root):
    root.mkdir(parents=True,exist_ok=True)
    publication=root/"publication"
    trace=root/"http.jsonl"
    schema=Draft202012Validator(json.loads(SCHEMA.read_bytes()))

    def command(label,*args):
        result=subprocess.run([str(cx),"registry", "catalog",*map(str,args),"--json"],
                              cwd=root,capture_output=True,timeout=120)
        (root/(label+".stdout")).write_bytes(result.stdout)
        (root/(label+".stderr")).write_bytes(result.stderr)
        assert result.returncode==0,(label,result.returncode,result.stderr)
        return json.loads(result.stdout)

    def publish(label,version):
        # Explicit fixture is collected by actual normal CX vcpkg adapter.
        source=root/("upstream-"+label)
        port=source/"ports"/"actual";port.mkdir(parents=True)
        (port/"vcpkg.json").write_text(json.dumps({"name":"actual","version-string":version,
                                                 "description":"Owned ordinary fixture"}),encoding="utf-8")
        view=root/(label+".json")
        command("collect-"+label,"collect","--provider","vcpkg","--registry","r",
                "--snapshot","source-"+label,"--from",source,"--out",view)
        report=command("publish-"+label,"publish-local","--catalog",view,
                       "--snapshot",label,"--out",publication)
        assert report["written"] and not report["consumptionAllowed"]
        index=json.loads((publication/"publication.json").read_bytes())
        entry=next(row for row in index["snapshots"] if row["id"]==label)
        return json.loads((publication/entry["path"]/"catalog.json").read_bytes())

    a=publish("first","1")
    with (root/"server.stderr").open("wb") as stderr:
        process=subprocess.Popen([str(server),"--publication",str(publication),"0"],cwd=root,
                                 stdout=subprocess.PIPE,stderr=stderr,text=True)
        try:
            with selectors.DefaultSelector() as selector:
                selector.register(process.stdout,selectors.EVENT_READ)
                assert selector.select(30),"actual server startup timed out"
                ready=process.stdout.readline().strip()
            (root/"server-startup.txt").write_text(ready,encoding="utf-8")
            assert ready.startswith("READY 127.0.0.1:"),ready
            port=int(ready.rsplit(":",1)[1])
            def get(path,status=200,headers=None):
                headers=headers or {}
                connection=http.client.HTTPConnection("127.0.0.1",port,timeout=15)
                try:
                    connection.request("GET","/api/v1"+path,headers=headers)
                    response=connection.getresponse()
                    actual=response.read()
                    observed=dict(response.getheaders())
                    with trace.open("a",encoding="utf-8") as out:
                        out.write(json.dumps({"request":path,"requestHeaders":headers,
                                              "status":response.status,"headers":observed,
                                              "body":actual.decode("utf-8")})+"\n")
                    assert response.status==status,(response.status,actual)
                    if status==304:
                        assert actual==b""
                        return None,observed
                    parsed=json.loads(actual)
                    schema.validate(parsed)
                    return parsed,observed
                finally:
                    connection.close()
            current,headers=get("/snapshots/current")
            assert current["snapshotId"]=="first" and current["item"]["publishedAt"] is None
            assert current["coverage"]["status"]=="unknown"
            tag=headers["ETag"]
            pinned,pinned_headers=get("/snapshots/first/manifest")
            assert pinned["manifest"]==a and pinned["snapshotId"]=="first"
            assert [row["path"] for row in pinned["shards"]]==[row["path"] for row in a["shards"]]
            assert len({row["shardId"] for row in pinned["shards"]})==len(a["shards"])
            get("/snapshots/current",304,{"If-None-Match":tag})
            get("/snapshots/first/manifest",304,{"If-None-Match":pinned_headers["ETag"]})
            b=publish("second","2")
            changed,changed_headers=get("/snapshots/current",200,{"If-None-Match":tag})
            assert changed["snapshotId"]=="second" and changed_headers["ETag"]!=tag
            assert get("/snapshots/first/manifest")[0]==pinned
            assert get("/snapshots/second/manifest")[0]["manifest"]==b
            missing,_=get("/snapshots/missing/manifest",404)
            assert missing["code"]=="snapshot-not-found"
            invalid,_=get("/snapshots/current?snapshot=first",400)
            assert invalid["code"]=="invalid-query"
        finally:
            process.terminate()
            try:
                process.wait(timeout=10)
            except subprocess.TimeoutExpired:
                process.kill();process.wait()


if __name__=="__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    for name in ("cx","server","directory"):
        parser.add_argument("--"+name,type=Path,required=True)
    args=parser.parse_args()
    run(args.cx.resolve(),args.server.resolve(),args.directory.resolve())
    print("actual local catalog loopback acceptance PASS")
