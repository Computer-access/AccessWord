# Accessible Office ಅನ್ನು Microsoft Store ಗೆ ಹಾಕುವ ಹಂತಗಳು

Store ಪ್ಯಾಕೇಜ್ (MSIX) ಗೆ Microsoft ತಾನೇ ಸಹಿ ಮಾಡುತ್ತದೆ, ಹಾಗಾಗಿ ಪ್ರಮಾಣಪತ್ರ ಕೊಳ್ಳಬೇಕಿಲ್ಲ. GitHub ನ `store` ಎಂಬ ಕೆಲಸ ಪ್ಯಾಕೇಜ್ ಅನ್ನು ತಯಾರಿಸುತ್ತದೆ.
ಅಂಟಿಸಬೇಕಾದ ಪಠ್ಯ, ಚಿತ್ರಗಳು: [store/STORE_LISTING.md](../store/STORE_LISTING.md) ಮತ್ತು `store/images`.

## 1. ಖಾತೆ (ಒಮ್ಮೆ ಮಾತ್ರ)
ಈಗಾಗಲೇ ಡೆವಲಪರ್ ಖಾತೆ ಇದ್ದರೆ ಹಂತ 2ಕ್ಕೆ ಹೋಗಿ.
1. https://storedeveloper.microsoft.com ತೆರೆಯಿರಿ. ಉಚಿತ ಖಾತೆ ಈ ಪುಟದಿಂದ ಮಾತ್ರ ಸಿಗುತ್ತದೆ.
2. **Get started for free** ಒತ್ತಿ, **Individual developer** ಆರಿಸಿ, ನಿಮ್ಮ Microsoft ಖಾತೆಯಿಂದ ಸೈನ್ ಇನ್ ಆಗಿ.
3. ಸರ್ಕಾರಿ ಗುರುತಿನ ಚೀಟಿ ಮತ್ತು ಸೆಲ್ಫಿಯನ್ನು ಫೋನ್‌ನಿಂದ ಕೊಡಿ. ಒಳ್ಳೆಯ ಬೆಳಕು ಮತ್ತು ಮೂಲ ಚೀಟಿ ಬೇಕು. ಚಿತ್ರ ತೆಗೆಯಲು ದೃಷ್ಟಿಯುಳ್ಳವರ ಸಹಾಯ ಬೇಕಾಗಬಹುದು.
4. ವಿವರಗಳನ್ನು ನೋಡಿ ಮುಗಿಸಿ, **Go to Partner Center dashboard** ಒತ್ತಿ.

ಪ್ರಕಾಶಕರ ಹೆಸರಾಗಿ ನಿಮ್ಮದೇ ಹೆಸರು ಕೊಡಿ. ಸಂಸ್ಥೆಯಂತೆ ಕೇಳಿಸುವ ಹೆಸರಿಗೆ Microsoft ಕಂಪನಿ ಖಾತೆ ಕೇಳುತ್ತದೆ. ವೈಯಕ್ತಿಕ ಖಾತೆ ವೃತ್ತಿ ಅಥವಾ ವ್ಯಾಪಾರಕ್ಕೆ
ಸಂಬಂಧಿಸದ ಆ್ಯಪ್‌ಗಳಿಗೆ. ದೇಶವನ್ನು ನಂತರ ಬದಲಿಸಲಾಗದು.

## 2. ಹೆಸರು ಕಾಯ್ದಿರಿಸುವುದು
1. https://aka.ms/submitwindowsapp ತೆರೆಯಿರಿ (Partner Center ನ Apps & games).
2. **New product**, ನಂತರ **MSIX or PWA app** ಆರಿಸಿ.
3. ಹೆಸರಾಗಿ `Accessible Office` ಬರೆದು **Check availability**, ನಂತರ **Reserve product name** ಒತ್ತಿ.

ಮೂರು ತಿಂಗಳೊಳಗೆ ಬಳಸದಿದ್ದರೆ ಹೆಸರು ಬಿಟ್ಟುಹೋಗುತ್ತದೆ. ಈ ಹೆಸರು ಈಗಾಗಲೇ ಬೇರೆಯವರ ಬಳಿ ಇದ್ದರೆ
ಬೇರೆ ಹೆಸರು ಕಾಯ್ದಿರಿಸಿ, ಹಂತ 3ರಲ್ಲಿ `MSIX_DISPLAY_NAME` ಮುಂದೆ ಅದನ್ನು ಬರೆಯಿರಿ. Access ಎಂಬುದು Microsoft ನ ಒಂದು ಆ್ಯಪ್‌ನ ಹೆಸರು, ಹಾಗಾಗಿ ಅದನ್ನು ಒಂದೇ ಪದವಾಗಿ
ಆ್ಯಪ್‌ನ ಹೆಸರಿನಲ್ಲಿ ಬಳಸಬೇಡಿ. ಯಾವ ಹೆಸರನ್ನು ಒಪ್ಪಬೇಕು ಎಂದು ಕೊನೆಗೆ Microsoft ತೀರ್ಮಾನಿಸುತ್ತದೆ.

## 3. ಪ್ಯಾಕೇಜ್‌ಗೆ ಬೇಕಾದ ಮೂರು ಮೌಲ್ಯಗಳು
Partner Center ನಲ್ಲಿ ಆ್ಯಪ್ ತೆರೆದು **Product management**, ನಂತರ **Product identity** ಒತ್ತಿ. ಅಲ್ಲಿರುವ ಇವನ್ನು ಹಾಗೆಯೇ `store/identity.txt` ನಲ್ಲಿ ಬರೆಯಿರಿ:

| Partner Center ನಲ್ಲಿ | store/identity.txt ನಲ್ಲಿ |
|---|---|
| Package/Identity/Name | MSIX_IDENTITY_NAME |
| Package/Identity/Publisher (CN= ಇಂದ ಶುರು) | MSIX_PUBLISHER |
| Package/Properties/PublisherDisplayName | MSIX_PUBLISHER_DISPLAY_NAME |
| ಕಾಯ್ದಿರಿಸಿದ ಹೆಸರು, Accessible Office ಅಲ್ಲದಿದ್ದರೆ | MSIX_DISPLAY_NAME |

ಇವು ಗುಟ್ಟಲ್ಲ. ಇವು ಇಲ್ಲದಿದ್ದರೆ `-test.msix` ಎಂಬ ಪರೀಕ್ಷೆಯ ಪ್ಯಾಕೇಜ್ ಬರುತ್ತದೆ, Store ಅದನ್ನು ತೆಗೆದುಕೊಳ್ಳುವುದಿಲ್ಲ.

## 4. ಪ್ಯಾಕೇಜ್ ಇಳಿಸುವುದು
GitHub ನ Actions ನಲ್ಲಿ `store` ಕೆಲಸದ ಇತ್ತೀಚಿನ ಓಟ ತೆರೆದು, ಪುಟದ ಕೊನೆಯ Artifacts ನಲ್ಲಿ **store-package** ಇಳಿಸಿ. ZIP ಒಳಗೆ `.msix` ಫೈಲ್ ಇದೆ.
ಅದನ್ನು ನಿಮ್ಮ ಕಂಪ್ಯೂಟರ್‌ನಲ್ಲಿ ನೇರವಾಗಿ ಇನ್‌ಸ್ಟಾಲ್ ಮಾಡಲಾಗದು, ಏಕೆಂದರೆ Store ಸಹಿ ಮಾಡುವವರೆಗೆ ಅದಕ್ಕೆ ಸಹಿ ಇರುವುದಿಲ್ಲ.

## 5. ಸಲ್ಲಿಸುವುದು
**Start submission** ಒತ್ತಿ, ಈ ಪುಟಗಳನ್ನು ತುಂಬಿ. ಪಠ್ಯ ಎಲ್ಲ STORE_LISTING.md ನಲ್ಲಿದೆ.
1. **Pricing and availability:** Free. ಮೊದಲು ನೀವೇ ಪರೀಕ್ಷಿಸಲು Audience ನಲ್ಲಿ **Private audience** ಆರಿಸಬಹುದು. ಒಮ್ಮೆ ಎಲ್ಲರಿಗೂ ತೆರೆದರೆ ಮತ್ತೆ ಖಾಸಗಿ ಮಾಡಲಾಗದು.
2. **Properties:** Category ಯಲ್ಲಿ Productivity, ಮತ್ತು ಖಾಸಗಿತನ ನೀತಿಯ ವಿಳಾಸ.
3. **Age ratings:** ಪ್ರಶ್ನೆಗಳಿಗೆ ನೀವೇ ಉತ್ತರಿಸಿ. ಆ್ಯಪ್ ಬಗ್ಗೆ ಬೇಕಾದ ಸಂಗತಿಗಳು STORE_LISTING.md ನಲ್ಲಿವೆ.
4. **Packages:** `.msix` ಫೈಲ್ ಹಾಕಿ. runFullTrust ಬಗ್ಗೆ ಎಚ್ಚರಿಕೆ ಬಂದರೆ ಅದು ಸಹಜ.
5. **Store listings:** ಇಂಗ್ಲಿಷ್, ನಂತರ Manage languages ನಿಂದ ಕನ್ನಡ ಸೇರಿಸಿ. ವಿವರಣೆ ಮತ್ತು ಚಿತ್ರಗಳನ್ನು ಹಾಕಿ.
6. **Submission options:** runFullTrust ಏಕೆ ಬೇಕು ಎಂಬ ಪಠ್ಯ ಮತ್ತು Notes for certification ಅಂಟಿಸಿ.
7. **Submit for certification** ಒತ್ತಿ.

## ಮುಂದಿನ ಆವೃತ್ತಿಗಳು
ಆವೃತ್ತಿ ಸಂಖ್ಯೆ `src/resource.h` ನಿಂದ ಬರುತ್ತದೆ. ಪ್ರತಿ ಬಾರಿ ಅದು ಹೆಚ್ಚಿರಬೇಕು ಮತ್ತು ಮೂರು ಭಾಗಗಳಿರಬೇಕು (3.1.0). ಹೊಸ ಪ್ಯಾಕೇಜ್ ಹಾಕಿ ಮತ್ತೆ ಸಲ್ಲಿಸಿದರೆ
ಬಳಕೆದಾರರಿಗೆ ಅದು ತಾನಾಗಿ ತಲುಪುತ್ತದೆ. ಹೊಸ ಬಗೆಯ ಫೈಲ್ ತೆರೆಯುವಂತಾದರೆ `store/filetypes.txt` ಮತ್ತು STORE_LISTING.md ಬದಲಿಸಿ.

## Notes for developers
- `store/make_msix.py` makes the package from the four programs in `build`, each an application of the package with its own name, icon and file types; `.github/workflows/store.yml` runs it, installs the package on
  Windows and uses it (`store/test_package.py`).
- Inside a package Windows puts `%APPDATA%\Accessible Office` into the package's own folder; settings of the setup version are read the first time.
- Smart App Control: Windows' own copy of its policy (`C:\Windows\schemas\CodeIntegrity\ExamplePolicies\SmartAppControl.xml`) trusts the
  signature of the Microsoft Store. The package gets that signature only from the Store.
- `runFullTrust` has to be explained in the submission; Microsoft decides about it during certification.
