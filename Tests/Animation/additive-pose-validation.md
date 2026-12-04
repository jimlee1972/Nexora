# Masked additive CPU pose layers — manual native cloud acceptance pending

AdditivePoseMixer owns compressed clips, local reference poses and masks; evaluation has no clock,
root-motion, event, transform or GPU authority. Authored layer order is explicit and independent of
sample-record order. The independent long-double Rodrigues/matrix oracle checks1,024 actual
compressed multi-axis/fractional-frame/three-layer evaluations with mask and weight endpoints,
additive translations and multiplicative scale ratios. It uses3x3 matrix powers/products rather
than the production quaternion delta kernel. Separate noncommuting orders and analytic principal
rotation cases cover both sides of pi and its exact antipodal tie.

Large-anchor cancellation fixtures require exact small residuals in three summation orders;
finite scale overflow and collapsed underflow reject whole outputs. Zero masks preserve signed
translation zero and tiny positive scales. Source replacement/destruction, independent copies,
assignment/moves and owning outputs verify lifecycle. Invalid IDs, skeleton/counts/references,
clips/masks, latent zero-weight bad frames and nonfinite/out-of-range weights refuse without
replacing bindings.16 layers and512 joints are exercised; two actual512x1024 clips reach exactly
1,048,576 aggregate samples, with an extra one-frame layer rejected transactionally.

```text
ADDITIVE_POSE layers16=1 joints512=1 samples1048576=1 matrix_oracle1024=1 masks=1 order=1 principal_pi=1 compensated=1 scale_bounds=1 ownership=1 transactional=1
```

The optional real character consumer compares child palettes to an independent analytic rotation/
scale/translation inverse-bind matrix while the masked root stays in place.360 actual motor ticks
match the independent authored-loop/window trajectory and flat-floor contact; duplicate ticks
cannot apply motion again. Layered transitions and interruption compare the existing consumer to
independently authored analytic TRS targets. Zero-time interruption, three streaming holds/resume
and Seek/bootstrap preserve visual history and root authority. A real wall shortens movement
without replaying the rejected interval. Finite local TRS that overflow hierarchy matrices and
actual motor-position overflow leave pose/time/actor/tick unchanged; same-tick retries equal an
untouched independent owner. The overlay changes the target pose, never the authoritative root delta.

```text
ADDITIVE_CHARACTER palette=1 actual_motor=1 root_once=1 inertia_interrupt=1 streaming_hold=1 rollback=1 same_tick=1 replay360=1
```

All four profiles must produce actual CMake File API/compile-command proofs for nine Animation
sources across eight enabled/disabled/linkage/Shipping/headless configurations. Animation still
links only Foundation; Runtime gets no reverse dependency. Existing event profile proofs now count
nine actual sources. Headless strips Animation and executes the source/feature graph checks;
additive and actual motor execution occur only in both enabled client link modes.

```text
ANIMATION_ADDITIVE_PROFILES graphs=8 sources=9 foundation_only=1 stripping=1
```

Manual cloud acceptance is pending across client97/headless43 per link mode,280 total. Exact source/
recipe/JUnit sets, three proof categories and selected source hashes must match with no selected
skip/failure/error. No local configure/build/CTest or native inference/codec/fixtures were executed.
GPU additive, state/clock/event/cook/authoring, devices/performance and full animation gates stay open.
