These files exercise CPS identity selection, module references and MSVC action /
compilation-database construction, including explicit import closures, separate
CPS packages and workspace propagation. The .ifc files are inert text fixtures.
They are never compiled or executed by these cases and do not represent valid
MSVC artifacts. A real build requires installed IFCs produced by the matching
compiler and profile; cl retains responsibility for consuming those bytes.
