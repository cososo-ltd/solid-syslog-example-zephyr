# SolidSyslog example for Zephyr

An example of adding [SolidSyslog](https://github.com/cososo-ltd/solid-syslog) to a Zephyr
application that already exists. Each release of the library has its own branch here. The
first commit on that branch is the application with no SolidSyslog in it, and every commit
after it is one stage of adding it, stating what it changes. The application runs under
QEMU as `mps2/an385`, and on ST's NUCLEO-F767ZI.

This branch holds only this page, and the workflows and scripts that write the others. The
application is on the release branches, and each one's README says how to build and run it.

## Releases

| Branch | SolidSyslog | Pinned at | Zephyr |
|---|---|---|---|
| [`release/0.6.0`](https://github.com/cososo-ltd/solid-syslog-example-zephyr/tree/release/0.6.0) | 0.6.0 | `9d2b23c` (`v0.6.0`) | 4.5.1 |
| [`release/0.7.0`](https://github.com/cososo-ltd/solid-syslog-example-zephyr/tree/release/0.7.0) | 0.7.0 | `48b0c08` (`v0.7.0`) | 4.5.1 |

A release branch pins SolidSyslog at the commit its `v<version>` tag names, and Zephyr at
the release SolidSyslog's own CI built its Zephyr targets against at that tag. Both are in
the branch's `west.yml`, so `west update` fetches exactly what the release was built and
run with.

The commit at a release branch's tip holds no source. It is the evidence: under
`evidence/`, each stage's log, twister's reports, its manifest with every project resolved
to a commit, and Zephyr's hardening report on its build, from one run that built and ran
every stage. The same files are attached to that release's
[GitHub release](https://github.com/cososo-ltd/solid-syslog-example-zephyr/releases),
tagged `v<version>` at the branch tip.

## Release branches are permanent

The SolidSyslog documentation links these branches by name, and that documentation ships
in signed, version-stamped bundles. A release branch is created once, when its release is
published, and is never deleted or rewritten.

## A release is cut by the Release workflow

Once SolidSyslog's `v<version>` tag exists, the **Release** workflow makes this example's
release of the same version. It is run from the Actions tab with the version and the commit
that tag names:

```bash
gh workflow run release.yml --repo cososo-ltd/solid-syslog-example-zephyr \
  -f version=<version> -f tag=<full SHA of SolidSyslog's v<version>> -f dry-run=false
```

It takes the stages from `wip/next` and writes them again pinned at the tag, with each
stage's README naming `release/<version>`. It then builds and runs every stage of what it
wrote, as the **Sweep** workflow does, and commits that run's output at the tip under
`evidence/`. Last it pushes `release/<version>`, creates this repository's `v<version>`
tag and GitHub Release with `sweep-<version>.zip`, and adds the row to the table above.

The release is refused unless:

- SolidSyslog's `v<version>` is the commit named, and neither `release/<version>` nor a
  `v<version>` tag exists here.
- Every link from SolidSyslog's documentation at the tag to a release branch here is to
  `release/<version>`.
- Every stage builds for both boards, and passes twister and its own check under QEMU.

`dry-run` is ticked unless it is cleared. A dry run reports each check that would refuse
the release, builds the branch anyway and pushes nothing; the branch is in the run's
`release` artifact as a Git bundle, beside the Release's description, the zip and the
README. A dry run takes any commit of SolidSyslog in place of the tag's, so a release can
be rehearsed before the tag exists.

## `wip/next` is rewritten

Between releases, `wip/next` holds the next release's stages pinned at a recent commit of
SolidSyslog's `main`. The **Sweep** workflow writes it again whenever a change to the
library could reach this example, and then builds and runs every stage of it, so nothing
should link it or build on it. A release branch is the published form.

A stage is one commit, and its message names it in a trailer, `Stage: <slug>`. A stage is
fixed on `wip/next` by amending its commit. The next rewrite starts from what it finds
there, and the fix is carried forward:

```bash
git fetch origin && git switch --detach origin/wip/next
# edit, then fold the change into the stage's own commit
git commit -a --fixup <stage commit>
GIT_SEQUENCE_EDITOR=true git rebase -i --autosquash --root
git push --force-with-lease=wip/next origin HEAD:wip/next
```

Every push of `wip/next` or of a release branch also runs that branch's own **Build** and
**macOS** workflows, which build and run its tip on Linux, Windows and macOS from a
workspace made as its README's steps make one.

## License

This example's own code is [0BSD](LICENSE) - completely open, no conditions. Each release
branch's README says what its workspace fetches, and under which licenses.
