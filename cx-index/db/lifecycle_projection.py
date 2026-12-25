# SPDX-License-Identifier: Apache-2.0
"""Exact native Conda lifecycle evidence only; never infer disappearance."""
import json


def _text(value):
    return isinstance(value,str) and bool(value) and "\0" not in value


def file_coordinate(record):
    revision=record.get("identity",{}).get("revision")
    if not isinstance(revision,dict): return None
    s,f=revision.get("subdir"),revision.get("filename")
    return (s,f) if _text(s) and _text(f) else None


def _platforms(coverage):
    rows=coverage.get("platforms",[])
    if not isinstance(rows,list): raise ValueError("invalid native Conda platform evidence")
    result=set()
    for row in rows:
        if not isinstance(row,dict) or not _text(row.get("subdir")) or not _text(row.get("sourcePath")):
            raise ValueError("invalid native Conda platform evidence")
        if row["sourcePath"] not in (row["subdir"]+"/repodata.json",row["subdir"]+"/current_repodata.json"):
            raise ValueError("unsupported native Conda evidence source path")
        result.add((row["subdir"],row["sourcePath"]))
    return result


def explicit_removed(provider,coverage):
    if provider!="conda" or "removed" not in coverage: return {}
    rows=coverage["removed"]
    if not isinstance(rows,list): raise ValueError("invalid native Conda removal evidence")
    if not rows: return {}
    if coverage.get("status") not in ("complete","partial"):
        raise ValueError("failed/unknown coverage cannot assert removal")
    platforms=_platforms(coverage);result={}
    for row in rows:
        if not isinstance(row,dict) or not all(_text(row.get(k)) for k in ("subdir","filename","sourcePath")):
            raise ValueError("invalid native Conda removal entry")
        if (row["subdir"],row["sourcePath"]) not in platforms:
            raise ValueError("unrepresented native Conda removal source")
        key=(row["subdir"],row["filename"])
        if key in result and result[key]!=row:
            raise ValueError("conflicting native Conda removal evidence")
        result[key]=row
    return result


def observed_evidence(provider,token,coverage,record):
    if provider!="conda" or coverage.get("status") not in ("complete","partial"): return False
    coordinate=file_coordinate(record)
    observed=record.get("observed",{})
    return (coordinate is not None and isinstance(observed,dict) and observed.get("snapshot")==token
            and (coordinate[0],observed.get("sourcePath")) in _platforms(coverage))


def reason(row):
    return json.dumps(row,ensure_ascii=False,sort_keys=True,separators=(",",":"))


def native_yank_state(provider,token,coverage,record):
    """Explicit native source flag, distinct from converter's default false.

    None means no explicit original release-level yanked flag. Missing false
    after a known yank cannot authorize restoration.
    """
    observed=record.get("observed",{})
    package=record.get("package",{})
    native=observed.get("sourceFormat")=="cx-index/1" or coverage.get("sourceFormat")=="cx-index/1"
    if not native:
        if observed.get("yanked") is True or package.get("yanked") is True:
            raise ValueError("unsupported yanked observation")
        return None
    identity=record.get("identity",{})
    if (provider!="cx" or coverage.get("sourceFormat")!="cx-index/1"
        or coverage.get("status") not in ("complete","partial")
        or observed.get("sourceFormat")!="cx-index/1" or observed.get("snapshot")!=token
        or observed.get("indexPath")!=coverage.get("nativeIndexFile")
        or not _text(observed.get("indexPath"))
        or observed.get("metadataOnly") is not True or observed.get("resolverAuthorized") is not False
        or observed.get("nativeId")!=identity.get("nativeId") or not _text(identity.get("nativeId"))):
        raise ValueError("native yank evidence source mismatch")
    release=package.get("release")
    if not isinstance(release,dict) or type(observed.get("yanked")) is not bool or type(package.get("yanked")) is not bool:
        raise ValueError("malformed native yank evidence")
    if "yanked" not in release:
        if observed["yanked"] or package["yanked"]: raise ValueError("contradictory native yank flag")
        return None
    flag=release["yanked"]
    if type(flag) is not bool or observed["yanked"] is not flag or package["yanked"] is not flag:
        raise ValueError("contradictory native yank flag")
    return flag
