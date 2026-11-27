---
title: Modern and Classic Design, Light and Dark
index: Modern design; Classic design; Design!Modern or Classic; Light mode; Dark mode; Colour scheme; Color scheme, see Colour scheme; Moon button; Sun button; Welcome page; Welcome card colour
---

# Modern and Classic Design, Light and Dark

OSCAR offers two choices about how it looks, and they can be combined freely:

- **Modern or Classic design**: the layout of the Welcome, Daily and Overview pages.
- **Light or Dark**: the colours of the whole program.

Neither changes your data or any figure OSCAR calculates.

## Switching quickly

[[idx:Moon button]] [[idx:Sun button]]
Two small buttons sit at the right-hand end of the row of tabs (Profile, Welcome, Daily, Overview, Statistics, Insights) at the top of the main window:

| Button | What it does |
|---|---|
| Design button | Switches between the Modern and Classic pages. Its tooltip says which one it switches to. |
| Moon / sun button | The moon switches to dark mode, the sun back to light mode. |

Both choices are remembered for the next time OSCAR starts. The same choices are in [Preferences → Appearance](preferences.md#other-visual-settings) (see below).

On some systems the moon/sun button is not shown, because OSCAR cannot change colours while it is running there. Choose the colours in Preferences instead; OSCAR then restarts to apply them.

## Modern and Classic design

[[idx:Modern design]] [[idx:Classic design]] [[idx:Design!Modern or Classic]]
**Modern** is the default. It gives the Welcome, Daily and Overview pages a cleaner layout of cards and outlined graphs, made to read well in both light and dark mode. **Classic** keeps these pages as they were in versions of OSCAR 2, for anyone who prefers that layout.

Everything you can see or do on a Classic page has a place on the Modern one. What differs is mainly the layout:

### Welcome page

[[idx:Welcome page]]
The Classic Welcome page has the earlier buttons and a summary of your last night. The Modern Welcome page has:

- large buttons with icons for **Import CPAP data**, **Oximetry wizard**, **Daily view**, **Overview**, **Statistics** and **Insights** (no Insights button when the page is [turned off](preferences.md#general-settings));
- a strip for your most recent night: the machine and its picture, the date, and the therapy mode;
- cards for that night's figures (time used, AHI, events, pressure, leak rate, large leaks, flow limitation, sessions, and oximetry when the night has it), each compared with your averages for the 7 and 30 nights before, with arrows showing whether it went up or down;
- a gear button to choose which cards are shown.

### Daily page

| Modern | Classic |
|---|---|
| The Details tab is a column of cards: AHI with its comparison to your recent average, then the machine and its settings, events, statistics, and cards you can open for the event breakdown, oximeter information, device settings and sessions | The Details tab as a single page of tables |
| A line above the graphs names the machine, its mode and its pressures, so they show in every screenshot | |
| Each graph is an outlined card with its title and unit at the top, and a menu button for its options | Graph titles run down the left side; options are on the right-click menu |
| One time axis below all the graphs, and gaps between sessions shaded with diagonal lines | Each graph has its own time axis |
| Flags, Graphs, Layout and Help buttons above the graphs | Buttons below the graphs |
| Messages such as *No CPAP data is available for this day* in coloured boxes | Messages in the Details page |

In Modern design, click a card's header to close or open it. OSCAR remembers which cards you have closed.

### Overview page

| Modern | Classic |
|---|---|
| The range buttons, dates and number of nights in a bar at the top, with the Graphs, Layout and Help buttons | Range and date controls at the bottom |
| A row of statistics for the days shown, each compared with the same number of days before | |
| Each graph is an outlined card with a menu button; one shared date axis below the graphs | Rotated titles at the left; each graph has its own date axis |

The [Daily](daily.md) and [Overview](overview.md) pages of this guide describe what each page shows; [Working with graphs](graphs.md) explains zooming, moving and pinning, which work the same way in both designs.

The Profiles, Statistics and Insights pages, the menus and the dialogs are the same in both designs. The right sidebar shows Bookmarks and Records as square boxes with the Classic pages and as rounded cards with the Modern pages.

## Light and dark mode

[[idx:Light mode]] [[idx:Dark mode]] [[idx:Colour scheme]]
Dark mode shows OSCAR with light text on dark backgrounds, which many people find easier on the eyes at night. It covers the whole program: the pages, the graphs, the sidebars and the dialogs. Graph colours are adjusted where needed so lines and bars stay clear on a dark background.

The **Colour scheme** setting in [Preferences → Appearance](preferences.md#other-visual-settings) has three choices:

Follow system
:   Light or dark, as set in your computer's settings. This is the default.

Light
:   Always light.

Dark
:   Always dark.

The moon/sun button sets *Light* or *Dark*. To go back to following your computer, choose *Follow system* in Preferences.

!!! note "Printed reports"
    Printed graphs keep their light colours, whichever mode OSCAR shows on screen.

## Related settings

These are all in [Preferences → Appearance](preferences.md#other-visual-settings):

Use Modern design
:   Ticked for the Modern pages, unticked for the Classic pages. The same as the design button.

Welcome card colour
:   [[idx:Welcome card colour]] For the Modern Welcome page only. **Plain**: no card colour, only the arrows are coloured. **By group**: a tint shows the kind of figure (breathing, mask or usage). **By status**: a card turns green or red when the night is better or worse than both of your averages.

Use system tooltip colors
:   Shows tooltips in your system's colours instead of OSCAR's black on yellow.

Use Fusion theme
:   Draws OSCAR with Qt's Fusion style, the same on every system. OSCAR restarts when you click OK.
