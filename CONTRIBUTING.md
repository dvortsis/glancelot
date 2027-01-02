# Contributing

Thanks for wanting to help. Here is what works best.

## Report a problem or share an idea

[Open an issue](https://github.com/dvortsis/glancelot/issues). For a problem, tell us the version from **Settings > About**, your system, what you did and what happened. A screenshot often says it best.

Please don't attach photos that you wouldn't show to everyone: issues are public. For anything that could harm other users, see [SECURITY.md](SECURITY.md).

## Change the code

1. For more than a small fix, open an issue first, so that nobody does the work twice.
2. Build and test as [BUILDING.md](BUILDING.md) says.
3. Work on a branch of your own and open a pull request to `main`.

A few things to know:

- **Commit messages and pull request titles** look like `fix(grid): keep the selection while a folder loads`. [docs/RELEASING.md](docs/RELEASING.md#commits) lists the types. A check in the pull request tells you when one doesn't fit.
- **Add a test** that fails without your change. Tests use made-up files in a folder of their own, never real photos.
- **Viewing never changes a photo.** Anything that writes, moves or deletes files needs special care, so please say in the pull request how it can go wrong and what happens then.
- **No network access, accounts or telemetry** in the app.
- **A new library** needs a licence that fits GPL-3.0, a fixed version and an entry in [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md). Ask first.

[AGENTS.md](AGENTS.md) holds the detailed rules of the sessions that build most of Glancelot. You don't have to read it for a small change.

## Licence

Your code becomes part of Glancelot under the GNU General Public License, version 3 or later ([LICENSE](LICENSE)). Only send what you wrote yourself or may pass on under that licence.

The Glancelot name, the knight and the icons are not under that licence. All rights to them are reserved. You may pass them on unchanged together with the app.
