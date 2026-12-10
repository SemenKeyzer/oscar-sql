---
title: Insights
index: Insights; Time at maximum pressure; Events by pressure; Nights to read with care; Usage pattern; Mask-off time; Settings changes!comparing AHI; Experimental features
---

# Insights

The **Insights** page looks for patterns across many nights: how your AHI changed when your settings changed, how much time you spend at your maximum pressure, which nights may be less reliable than they look, and when your mask usually comes off. For one night in detail, use the [Daily view](daily.md).

[[idx:Insights]] [[idx:Experimental features]]

!!! warning "Experimental feature"
    Insights is new and still being tested. What it shows and how it is worked out may change in later versions. Check anything that matters against the [Daily view](daily.md) and the [Statistics](statistics.md) page.

Insights describes what happened. It doesn't tell you what to change: talk to your clinician before changing your settings.

## Opening the page {.noindex}

- The **Insights** tab at the top of the window, after **Statistics**.
- *View → View Insights*.
- The **Insights** tile on the [Modern Welcome page](appearance.md#welcome-page).

Insights needs CPAP data. Until you import a night, the page says so and shows nothing else. It is worked out when you open it, and again after an import or a change that affects it, so it can take a moment to appear with a lot of data.

To hide the page, untick *Show Insights page* in [Preferences → General](preferences.md#general-settings). That removes the tab, the Welcome tile and the View menu entry.

## What the page covers {.noindex}

The heading shows the last 90 days the page covers, ending on your last CPAP night. The pressure and the data-and-habits sections use those 90 days. The settings section covers your whole history.

Insights uses AHI or RDI, whichever you chose as the *Preferred major event index* in [Preferences → CPAP](preferences.md#general-cpap-and-related-settings).

## Pressure (automatic modes)

[[idx:Time at maximum pressure]] [[idx:Events by pressure]]
This section appears only when some nights in the last 90 days were in an automatic mode (APAP or automatic bilevel). Fixed-pressure nights are left out of it.

Time at maximum pressure
:   The share of mask-on time when the pressure was within 0.2 cmH2O of the device's maximum pressure setting. For automatic bilevel it uses IPAP and the maximum IPAP setting.

Events by pressure
:   Obstructive apneas and hypopneas per hour, by the pressure at the moment each event began (EPAP for automatic bilevel). The card lists the three pressures with the highest rates, with the time spent at each. Pressures used for less than half an hour in total are left out, so a pressure visited for a few minutes does not top the list.

## Data and habits

[[idx:Nights to read with care]] [[idx:Usage pattern]] [[idx:Mask-off time]]
Nights to read with care
:   How many of the nights have a reason their AHI may be less reliable than it looks, and how many nights have each reason:

    - large leak for more than 5% of the night;
    - used for less than your *Compliance defined as* hours ([Preferences → Clinical](preferences.md#clinical-tab));
    - more than 3 sessions in the night;
    - summary data only (no detailed data for some session).

    A night can have more than one reason. A night without leak data is never counted for large leak.

Usage pattern
:   - **Mask usually comes off**: the typical (median) time your last session of the night ends.
    - **Spread, middle half of nights**: how much that time varies, in minutes. Half your nights end within this window.
    - **Sessions a night**: the typical (median) number of sessions.

## Settings changes

[[idx:Settings changes!comparing AHI]]
This card covers your whole history. Each row is a period on the same settings, newest first, with its dates, number of nights, mode, pressure, pressure relief and AHI. A setting that changed at the start of a period is highlighted. The periods are the same as those in the device table on the [Statistics](statistics.md) page, and *Combine similar machines* in [Preferences → Appearance](preferences.md#other-visual-settings) affects both in the same way.

Under each row, OSCAR compares the period's AHI with the nearest earlier period of at least 5 nights on the same device, and labels the result:

| Label | Meaning |
|---|---|
| **Lower** | AHI fell by more than normal night-to-night variation, and by at least 1 event per hour. |
| **Higher** | AHI rose by more than normal night-to-night variation, and by at least 1 event per hour. |
| **Small change** | The change is real, but less than 1 event per hour. |
| **No real change** | The change is within normal night-to-night variation. |
| **Too few nights** | The period has fewer than 5 nights, so it is not compared. |
| **Device changed** | A new device started this period. Devices may score events differently, so it is not compared with the previous one. |
| (no label) | The first period, or no earlier period of at least 5 nights to compare with. |

Below the label are the numbers behind it: the change in events per hour and its 95% range. The range comes from redrawing the nights of both periods 1,000 times. If it includes 0, the change is within normal variation. When the periods just before are too short to compare with, the line also says which earlier period was used.
