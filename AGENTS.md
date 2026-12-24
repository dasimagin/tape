# Developing principals

- Make the smallest change that fulfills the user's request. Preserve existing
  wording, style, and formatting. Suggest improvements separately. If anything
  is unclear or outside the request, always ask and wait for confirmation
  before acting.
- Discuss the design with the user, agree on it, and document it before
  starting implementation.
- Keep commits small and self-contained. Each commit should make one coherent
  change and leave the project in a state that builds and passes all tests.
- Agents must not mention their co-authorship in commits or pull requests.
- Agents must edit files explicitly with their edit tool so that the user sees
  the diffs. Use scripts and other tools only for trivial replacements and
  refactorings.
- After editing C sources or headers, run `bazel run //:format` to format
  them and `bazel run //:format -- --dry-run` to verify formatting before
  committing.
- Keep Tape flexible while prioritizing high read and write throughput and
  low seek latency.
- Use English and ASCII characters only in code, comments, documentation,
  and commit messages.
- For short, single-sentence comments after code on the same line, start
  with a lowercase letter and omit the final period. Standalone documentation
  comments (`//` or `/* ... */`) may use normal capitalization and punctuation.
- Prefer wrapping comments at sentence boundaries. If only a few words of
  the next sentence fit, move the whole sentence to the next line.

## Style guide

### C/C++

- Use `.c` for C sources, `.cpp` for C++ sources, and `.h` for headers in both
  languages.
- In C, use `snake_case` for functions. Prefix public functions with
  `tape_`, as in `tape_writer_add_topic`. Static functions may omit the prefix.
- In C++, use `PascalCase` for types and enum values, `camelCase` for functions
  and methods, and `snake_case` for variables, parameters, and namespaces.
  For example, use `TopicId`, `addTopic`, and `topic_id`.
- Separate function and method declarations and definitions with a blank line.
- Prefer starting method names with a verb. Omit it when a shorter name is
  clearer.
- Use `const` wherever possible, including for function parameters and local
  variables. This makes it clear to readers which values cannot change.
- Use a trailing comma in multiline initializer lists. Omit it in single-line
  initializers.
