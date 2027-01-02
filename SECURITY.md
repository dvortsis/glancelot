# Security

Found something in Glancelot that could harm the people who use it? Thank you for telling us first.

## How to report it

Please don't open a public issue. Use GitHub's private form instead: [report a vulnerability](https://github.com/dvortsis/glancelot/security/advisories/new). Only you and the maintainer can read what you write there. You need a free GitHub account.

If the form isn't available, [open an issue](https://github.com/dvortsis/glancelot/issues) that says only that you would like to report a security problem. Leave out every detail, and we'll find a private way to talk.

It helps to know:

- the version, from **Settings > About** or `glancelot --version`
- your system, and whether you use the Windows app, the Linux package or the Docker image
- what happens, and the steps that lead to it
- the file that causes it, if there is one and you may share it. Send it only through the private form

## What happens next

Glancelot is made by one person in their spare time, so there is no promised response time. I try to answer every report. We then look into it together, and the fix comes out as a new version. We'll thank you by name in the release notes if you'd like that.

## Which versions get fixes

The latest release. Please update before you report, in case it's fixed already.

## What counts

Glancelot opens files that other people made, so this is what matters most:

- a photo, sidecar or settings file that makes Glancelot run code, read or change other files, or crash again and again
- a file operation that loses or overwrites photos without asking
- a way into the browser desktop of the Docker image without its password

Glancelot sends nothing over the network and doesn't look for updates. If you see it do that, we'd like to hear about it too.

The Windows files aren't signed, so Windows warns about them. That is known. [Check your download](docs/INSTALLING.md#check-your-download) shows how to make sure that a file arrived unchanged. It can't show more than that, because the checksum comes from the same place as the file.
