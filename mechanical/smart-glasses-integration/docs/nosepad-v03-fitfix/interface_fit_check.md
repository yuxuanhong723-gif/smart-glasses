# Nosepad connector interface fit check

Revision: `nosepad-v03-fitfix`

## Corrected dimensional relationship

| Check | PETG frame tongue | TPU nosepad slot | Result |
|---|---:|---:|---|
| Width | 2.60 mm | 2.80 mm | 0.20 mm total clearance, 0.10 mm per side |
| Centerline | Anchor-to-pad-center vector | Same normalized vector | Aligned |
| Engagement footprint | Approximately 7.0 mm inside pad envelope | 7.70 mm centerline length | Slot covers the full tongue projection |
| Z-direction engagement | Tongue tip at -23.281 mm | Blind-slot floor at -23.400 mm | 0.119 mm closed-end clearance |
| Slot depth | — | 4.20 mm in a 5.20 mm pad | 1.00 mm TPU back wall retained |

## Fit intent

- The interface is a sliding assembly fit rather than an interference fit.
- TPU elasticity supplies retention; the PETG tongue does not need to deform.
- The slot extends 0.20 mm beyond the nominal pad entry boundary and 0.50 mm beyond the nominal tongue endpoint along the centerline.
- The rectangular profile prevents nosepad rotation about the insertion axis.

## FDM manufacturing notes

- Print the TPU nosepad with its flat blind-slot back wall on the build plate and the skin-contact face upward.
- Do not generate supports inside the slot.
- Remove elephant-foot and stringing from the slot entrance before test assembly.
- First print one nosepad as a fit coupon. If the actual printer produces a tight fit, increase slot width to 2.90 mm; if loose, reduce it to 2.70 mm.

## Verification result

- G18 and G19 each contain one solid body.
- A03 contains G17, G18 and G19 as three visible, unsuppressed components.
- Native SolidWorks, STEP and STL outputs exist for the three parts.
- Native SolidWorks and STEP outputs exist for the assembly.
- Generated previews are non-blank and the SolidWorks rule-based review status is `pass`.
