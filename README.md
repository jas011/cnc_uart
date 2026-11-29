# Daily Training Diary (TR-103)

**Project:** Automation of Front Brake Rotor (*Tawa*) Facing Lathe Machine

**Student:** Jaskirat Singh (URN: 2302566 | CRN: 2315110)

**Department:** Computer Science & Engineering, GNDEC Ludhiana

**Partner Organizations:** Morning Star & Satnam Motors (Supervisor: Mr. Harjeet Singh)

**Duration:** 25 June 2026 – 7 August 2026 (Monday to Friday)

---

### Week 1: Problem Study, Workshop Inspection & Market Sourcing (25 June – 26 June 2026)

* **Thursday, 25 June 2026:** Reported to Mr. Harjeet Singh at Satnam Motors and visited Morning Star workshop to inspect the existing front brake rotor (*tawa*) facing lathe machine. Studied the manual cross-slide feed mechanism, spindle speed, and observed how uneven handwheel feeding causes surface chatter and grooves on brake discs.
* **Friday, 26 June 2026:** Measured the cross-slide stroke length, mounting clearances, and torque requirements for automating the feed axis. Prepared a Bill of Materials (BOM) covering the ball-screw linear actuator, NEMA stepper motor, DM860 driver, ESP32-C3 Super Mini, and dual-rail power supplies.

---

### Week 2: Market Visits, Procurement & Component Testing (29 June – 3 July 2026)

* **Monday, 29 June 2026:** Visited the local industrial and electronics market in Ludhiana to source the ESP32-C3 Super Mini microcontroller, LMS1117 3.3V voltage regulator, isolated 220V-to-5V converter, and 220V-to-48V industrial SMPS.
* **Tuesday, 30 June 2026:** Visited **Avilash Engineering Corp** to inspect and purchase precision linear motion hardware, including the ball-screw linear actuator assembly, end-support bearings, and coupling components suited for heavy-duty lathe loads.
* **Wednesday, 1 July 2026:** Verified electrical specifications of the procured DM860 digital stepper driver and 48V SMPS on the workbench. Checked coil resistance and winding pairs (`A+/A-`, `B+/B-`) of the stepper motor using a multimeter.
* **Thursday, 2 July 2026:** Built and tested the isolated logic power stage stepping down 220V AC to 5V DC and regulating it to a clean 3.3V DC rail via the LMS1117 regulator with decoupling capacitors to prevent voltage drops during motor switching.
* **Friday, 3 July 2026:** Interfaced the ESP32-C3 with the DM860 driver (`PUL+`, `DIR+`, `ENA+`) in a common-cathode configuration. Verified basic step pulse generation and microstepping DIP-switch settings on the bench.

---

### Week 3: Lathe Machining, Drilling, Welding & Screw Centering (6 July – 10 July 2026)

* **Monday, 6 July 2026:** Conducted workshop lathe work to fabricate custom mounting brackets and adapter hardware needed to bridge the linear actuator with the brake rotor facing machine's cross-slide carriage.
* **Tuesday, 7 July 2026:** Performed precision drilling into the ball-screw end/coupling ball assembly and threaded/inserted a **10mm bolt** to create a rigid mechanical link for transmitting linear thrust to the tool carriage.
* **Wednesday, 8 July 2026:** Joined the 10mm bolt assembly permanently using arc/MIG welding at the workshop, ensuring adequate weld penetration while protecting the ball-screw threads from weld spatter.
* **Thursday, 9 July 2026:** Mounted the welded ball-screw assembly on a center lathe to perform **screw centering and truing**, eliminating radial runout and eccentricity introduced by thermal distortion during welding.
* **Friday, 10 July 2026:** Re-checked concentricity and axial alignment of the centered ball screw using a dial indicator, confirming smooth, binding-free rotation across the full travel length.

---

### Week 4: Bridging Actuator & Cutting Head (13 July – 17 July 2026)

* **Monday, 13 July 2026:** Attempted initial trial fitting to bridge the ball-screw actuator nut block with the lathe's cutting head cross-slide. Identified a critical geometric offset and angular misalignment between the actuator axis and the cast-iron slide ways.
* **Tuesday, 14 July 2026:** Analyzed the binding problem faced while bridging the actuator and cutting head—minor parallel misalignment caused mechanical jamming near the ends of the stroke. Designed an intermediate **machined aluminum mounting block** to compensate for the height and lateral offset.
* **Wednesday, 15 July 2026:** Machined and drilled the aluminum adapter block to match both the ball-screw nut bolt pattern and the cutting head carriage mounting holes.
* **Thursday, 16 July 2026:** The **Morning Star foreman visited the workshop** to assist in aligning, shimming, and rigidly joining the aluminum block to the cutting head carriage.
* **Friday, 17 July 2026:** Completed mechanical fastening of the aluminum bridge block with the foreman's guidance and manually turned the screw across its full stroke to verify zero binding and smooth carriage travel.

---

### Week 5: Firmware Development, Motion Profiles & S-Curve Control (20 July – 24 July 2026)

* **Monday, 20 July 2026:** Developed the core ESP32-C3 firmware to generate PWM/step pulses for the DM860 driver. Tested constant-speed linear motion on the coupled carriage and observed noticeable mechanical **jerks** at startup and sudden stops.
* **Tuesday, 21 July 2026:** Investigated stepper motion dynamics to eliminate startup/stopping jerks. Studied **trapezoidal velocity profiles** (linear acceleration, constant cruise velocity, linear deceleration) and implemented an initial linear ramp algorithm.
* **Wednesday, 22 July 2026:** Observed that while trapezoidal ramping reduced stalling, abrupt changes in acceleration at ramp corners still transmitted slight vibration to the heavy cutting head. Studied **S-curve acceleration profiles** to smooth out jerk (rate of change of acceleration).
* **Thursday, 23 July 2026:** Implemented a smooth S-curve / non-linear pulse-interval ramping algorithm on the ESP32-C3, achieving gradual torque buildup at start and cushioned deceleration at stop without step loss.
* **Friday, 24 July 2026:** Tuned microstepping resolution (1/16 step) alongside the S-curve parameters to achieve vibration-free low-speed feed suitable for carbide-insert rotor facing.

---

### Week 6: Mobile Web Interface & 2-Point Record Feature (27 July – 31 July 2026)

* **Monday, 27 July 2026:** Configured the ESP32-C3 in **Wi-Fi Soft-AP mode** with a WPA2 Wi-Fi PIN and built an embedded HTTP web server accessible via mobile browser (`192.168.4.1`) with touch buttons for `Forward`, `Reverse`, `Stop`, and `Speed`.
* **Tuesday, 28 July 2026:** Designed the **2-Point Record feature** so operators can teach the machine the exact inner and outer cut boundaries of any brake rotor (*tawa*) without manual measurements.
* **Wednesday, 29 July 2026:** Implemented step-counter position tracking in firmware to store **Point A (Start/Inner Edge)** and **Point B (End/Outer Edge)** coordinates in ESP32 memory when triggered from the mobile UI.
* **Thursday, 30 July 2026:** Programmed automated cycle execution between the two recorded points—allowing the cutting head to traverse smoothly from Point A to Point B at the set feed rate and automatically halt/return upon reaching the boundary.
* **Friday, 31 July 2026:** Tested the 2-point record workflow across different rotor diameters on the dry machine, verifying repeatable stopping accuracy within a fraction of a millimeter.

---

### Week 7: Control Board Assembly, Machine Mounting & First Live Job (3 August – 7 August 2026)

* **Monday, 3 August 2026:** Laid out and permanently assembled the complete machine controller and electronics—ESP32-C3 Super Mini, LMS1117 3.3V regulator, 220V-to-5V converter, 48V SMPS, and DM860 driver—onto a dedicated **mounting board** with neat wire routing and ferrule terminations.
* **Tuesday, 4 August 2026:** Added protective insulation, strain reliefs, and dust shielding to protect the control board from conductive cast-iron brake dust and workshop vibrations.
* **Wednesday, 5 August 2026:** Mounted the assembled controller board securely onto the brake rotor facing machine frame and connected the mains supply and shielded stepper motor cables.
* **Thursday, 6 August 2026:** Conducted full pre-operational safety checks, emergency stop verification, Wi-Fi mobile connection tests, and 2-point boundary calibration with a worn front brake rotor clamped on the spindle.
* **Friday, 7 August 2026:** **Ran the first live automated facing job** on a front brake rotor (*tawa*) at Satnam Motors under the supervision of Mr. Harjeet Singh. Recorded the 2 boundary points via mobile phone, initiated the S-curve automated feed pass, and achieved a smooth, uniform, chatter-free machined finish.
