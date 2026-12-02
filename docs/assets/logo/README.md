# Slate logo

| file | use |
| --- | --- |
| `slate-logo.svg` | symbol and name, in colour, for light backgrounds |
| `slate-logo-dark.svg` | colour icon with a white name, for dark mode and dark backgrounds |
| `slate-logo-reversed.svg` | icon and name all in white, for dark backgrounds and photos |
| `slate-logo-mono.svg` | one colour (black), for print and stamps |
| `slate-symbol.svg`, `slate-symbol-mono.svg` | the icon alone (copies of `packaging/icons/slate.svg` and `slate-symbolic.svg`) |
| `slate-wordmark.svg`, `slate-wordmark-white.svg` | the name alone, dark and white |

The symbol is the app icon: a tablet with a pen. The name is set in
[Plus Jakarta Sans](https://github.com/tokotype/PlusJakartaSans) Bold (SIL Open Font License 1.1),
converted to outlines, with the letter spacing set by hand rather than by the font's default kerning:
each pair is spaced so the average gap between the letters is the same.

## Grid

The units are the wordmark's own (1000 per em, the same as the font):

- **Cap height:** 745 (from the font's OS/2 table). The baseline is at 0.
- **x-height:** 536 (about 0.72 of the cap height).
- **Unit u:** the cap height divided by four, 186.

Construction:

- **Icon height:** 1.15 cap heights, centred on the middle of the cap height. The pen's top and
  the tablet's bottom both sit 56 units past the cap line and the baseline, so the icon's
  overshoot is the same above and below.
- **Tablet:** tilted 6.6°, as the app icon is. Its lowest corner is the lowest point of the icon.
- **Icon to name:** one unit (u).
- **Margin in the files:** 60 units on every side of the ink.

Guides used when checking a logo: baseline, x-height, cap height, and the middle between the
cap height and the baseline. The symbol files (`slate-symbol*.svg`) are the app icon and keep
their own geometry. The wordmark letters are spaced by hand, so the average gap between
letters is the same.
