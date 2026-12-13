{
  outputs = { self }: {
    forge.x86_64-linux =
      builtins.trace "PROBE-904ce7fdf4f8" (throw "PROBE-904ce7fdf4f8");
  };
}
