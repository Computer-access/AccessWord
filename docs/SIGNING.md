# Code signing

Windows shows a warning ("unknown publisher", SmartScreen) for unsigned programs, so the four programs and the
installer should be signed. Two ways:

## 1. Free signing for open-source projects: SignPath Foundation (recommended)
The [SignPath Foundation](https://signpath.org) signs open-source software for free with its own certificate,
when the files are built from the public source by GitHub Actions. This repository is prepared for it
(`.github/workflows/build.yml`).

Conditions (met in this repository): an OSI-approved licence (GPL-3.0, `LICENSE`); the README's
"Code signing policy" section; every signed file has the product name `Accessible Office` and the version from
`src/resource.h`; files are built only by GitHub Actions from this public source.
For the team: two-factor sign-in for everyone with write access; each release signing request is approved by
hand in SignPath by an owner of the Computer-access organization; nothing is signed that is not built here.

Steps (done once by the project owner):
1. Apply at https://signpath.org/apply and link this repository.
2. In SignPath, create two artifact configurations for the project:
   - `binaries`: the zip contains `AccessibleDoc.exe`, `AccessibleSheet.exe`, `AccessibleSlide.exe` and `AccessiblePDF.exe`; sign all four
     (Authenticode), product name `Accessible Office`.
   - `installer`: the zip contains `AccessibleOffice-Setup-*.exe`; sign it.
3. Link SignPath to the GitHub repository (Trusted Build System: GitHub.com) and create an API token.
4. In GitHub, repository Settings, Secrets and variables, Actions:
   - secret `SIGNPATH_API_TOKEN`
   - variables `SIGNPATH_ORGANIZATION_ID`, `SIGNPATH_PROJECT_SLUG`, `SIGNPATH_POLICY_SLUG`
     (`test-signing` first, `release-signing` when approved)
5. Publish a release with a new tag such as `v2.5.0`. The workflow builds, signs the programs, builds the
   installer from them, signs the installer and attaches it to the release.

Without the variables the workflow still builds everything, unsigned.

## 2. Your own certificate (optional)
With an Authenticode certificate in your Windows certificate store and the Windows SDK (`signtool.exe`):

    set SIGN_CERT_SHA1=<certificate thumbprint>
    sign.cmd

It signs the four programs in `build` and, if present, `build\AccessibleOffice-Setup-*.exe`. `installer.cmd` runs it by
itself when `SIGN_CERT_SHA1` or `CODESIGN_SHA1` is set.
