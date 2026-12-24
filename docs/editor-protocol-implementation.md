# Editor protocol command

The `serve` operation retains framed JSON-RPC on standard input and output. Windows switches both streams to binary mode before reading. Malformed JSON framing receives a JSON-RPC parse error; other framing faults terminate with a transport diagnostic on standard error. DAP continues to delegate to the project service.

The `lsp` and `tsp` kinds dispatch through the existing protocol message implementation. Responses that contain an initialization result have their capabilities replaced with the session's negotiated capabilities; the other result fields, including server information and lifecycle data, are retained.

`project-config` accepts an optional JSON object through the protocol input option and passes it with the selected project root to `project_configuration`. With no input, it sends an empty request. `facts` requires an explicit input file; it normalizes the declared observations and applies `cxc_editor_facts` before writing the result to standard output. These offline operations only read the explicitly named input file. No compiler or server is launched by them.

`query`, `capabilities`, and `debug-config` retain their existing operation paths. `query` continues to route type server, `cx/`, and LSP feature methods through their established providers. This command does not claim compiler semantics beyond supplied observations and does not expand the TSP or CX provider boundary.

Source is uncompiled and untested.