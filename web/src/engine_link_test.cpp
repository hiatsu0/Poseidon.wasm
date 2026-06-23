// Stage-2 link probe. Linked with `-Wl,--whole-archive libPoseidonWeb.a` to force
// every engine translation unit in, so the linker reports the COMPLETE set of
// symbols the engine references but the WASM build doesn't yet provide
// (platform functions, the excluded files' globals, third-party lib functions).
// That undefined-symbol list is the stage-2 backlog.
int main()
{
    return 0;
}
