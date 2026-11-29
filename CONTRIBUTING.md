# Contributing to LunaDash

LunaDash uses `dev` as its development branch. **Every contribution pull request must target `dev`.** Do not open pull requests against `main` or any other branch. A contribution PR with another base branch fails the `PR policy gate` and is not reviewed until it is retargeted to `dev`. 


## Pull request titles

The title is the patch name. It must say what the change does and carry tags that match the change types checked in the PR description:

```
[Category] Specific summary of the change
```

Use `[Source]`, `[Script]` and `[Other]`, in that order, for every change type the PR contains:

- `[Source] Fix compositor hang when parsing audio device names`
- `[Script] Report missing packages in install-dependencies.sh`
- `[Other] Pin LunaDash-Shell to the frosted overlay revision`
- `[Source][Other] Add video wallpapers and document the setting`

The summary must describe the final change for someone who has not read the discussion. Titles such as `Dev`, `Update`, `Fix bugs` or `[Source] Fix` are not accepted. If later commits change what the PR does or which types it touches, update the title.

## AI assistance disclosure

Every PR must state honestly whether AI tools helped produce it. This covers chat assistants, coding agents that edit files, run commands or open pull requests, and AI code completion, whenever they generated or changed any part of the PR: code, scripts, tests, documentation, translations, commit messages, or the PR description itself. Conventional spell checkers, formatters and linters that do not generate content do not need to be listed.

If AI tools were used, name each tool, state which parts it generated or changed, and explain how you checked the result. If an agent created the branch, pushed commits or opened the PR on your behalf, say so.

Using AI tools is not by itself a reason to reject a PR. You remain responsible for the whole change: read and understand every line, be ready to explain it in review, and list only validation you ran yourself, not results reported by a tool. If a reviewer finds that the disclosure is missing or inaccurate, you will be asked to correct it. Deliberate or repeated misreporting can lead to the PR being closed.

## Descriptions

Every PR must use the [PR template](.github/pull_request_template.md) and answer every question in it. Simple PRs can answer briefly; for larger changes, group related changes. Do not mark checks complete unless they were performed. Report failed or skipped checks explicitly, including policy failures.

Start the description with the problem and the observable result. Include:

- **Behavior:** what triggers the problem, what happened before, and what happens after the change.
- **Defaults and customization:** how the change improves the first-login experience or an optional setting, shortcut, module, or plugin. Omit this when unrelated.
- **Scope:** the affected features and source areas. Mention documentation or website changes only when they are actually part of the PR.
- **Validation:** the commands actually run, their results, and the platforms or hardware covered. For visible UI changes, include before/after screenshots from a real session and check smaller windows.
- **Limitations and release impact:** behavior still unverified, required dependencies, configuration changes, updated `shell-revision` or `slintlu-revision` pins, and whether users must log in again or restart.
