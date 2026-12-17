# Developing principals

- Take initiative and suggest improvements. If a change or decision is
  implicit or unclear, always ask the user and wait for confirmation before
  acting on it.
- Discuss the design with the user, agree on it, and document it before
  starting implementation.
- Keep commits small and self-contained. Each commit should make one coherent
  change and leave the project in a state that builds and passes all tests.
- After editing C sources or headers, run `bazel run //:format` to format
  them and `bazel test //:lint` to verify formatting before committing.
- Keep Tape flexible while prioritizing high read and write throughput and
  low seek latency.
- Use English and ASCII characters only in code, comments, documentation,
  and commit messages.
