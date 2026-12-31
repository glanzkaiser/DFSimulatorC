# DFSimulatorC v1.0

**DFSimulatorC++** is a modular, double-precision C++17 multiphysics simulation engine (`libDFSimulatorC++.so`) and real-time OpenGL 3.3 visualization suite, paired with **`DFSimulatorC++.pdf`**, a comprehensive **~385-page companion textbook and technical manual**.

Grounded in the curriculum of Halliday & Resnick's *Fundamentals of Physics (10th Edition)*, the project bridges closed-form analytical derivations with deterministic numerical simulation—allowing students, researchers, and engineers to study governing equations on the page and interactively test, perturb, and validate them in real-time 2D and 3D viewports.

---

## Key Architectural Principles

* **Strict Double-Precision Numerics:** All state variables, inertia tensors, thermodynamic properties, and PDE fluxes inside `libDFSimulatorC++.so` are evaluated in 64-bit IEEE 754 `double` precision (53-bit significand) to prevent catastrophic cancellation in long-horizon orbital mechanics, stiff spring-damper ODEs, and incompressible Navier–Stokes projections.
* **Two-Tier Decoupled Architecture:**
  * **Tier 1 (`src/`):** Compiles all pure mathematical and multiphysics kernels into a standalone shared library (`libDFSimulatorC++.so`) with public headers installed system-wide under `/usr/include/dfsimulatorc++/`.
  * **Tier 2 (`Visualizations/`):** Lightweight OpenGL 3.3 + GLFW + GLAD + Dear ImGui + ImPlot applications inheriting from a unified `ChapterBase` interface that query Tier 1 telemetry in real time.
* **Unified 2D Orthographic & 3D Perspective Rendering:** Press `Tab` at any time to toggle instantaneously between 2D schematic views and full 3D perspective camera navigation (`Camera`, `Renderer`).
* **Runtime Parameter & Medium Mutability:** Click directly on rigid bodies in the viewport to inspect or edit mass, velocity, restitution, and friction at runtime, or switch physical fluid/gas media presets (`Water`, `Syrup`, `MotorOil`, `Honey`, `Mercury`, `AirWind`, `CarbonDioxide`, `Helium`).

---

## Repository Structure

```text
DFSimulatorC++/
├── DFSimulatorC++.pdf                    # ~385-Page Companion Textbook & Manual
│
├── src/                                  # Tier 1: Core Physics Engine (libDFSimulatorC++.so)
│   ├── Makefile                          # Builds shared library & installs headers
│   ├── MathTypes.h / .cpp                # Double-precision vectors, matrices & tensors
│   ├── Integrators.h / .cpp              # Symplectic Verlet, Forest-Ruth & RK4 solvers
│   ├── MechanicsGravity.h / .cpp         # Keplerian orbits, N-body & shell theorem
│   ├── RigidBodyWorld.h / .cpp           # Impulse/PGS contacts, torque & rolling dynamics
│   ├── FluidNavierStokes.h / .cpp        # 2D/3D incompressible viscous Navier-Stokes solver
│   ├── FVM1D.h / .cpp                    # Conservative 1D Finite-Volume Method (FVM) PDEs
│   ├── GasMedium.h / .cpp                # Fluid & gas material property presets
│   ├── ThermoKineticEntropy.h / .cpp     # Heat engines, kinetic theory & statistical entropy
│   ├── WavesAcoustics.h / .cpp           # Wave propagation, standing harmonics & Mach cones
│   └── MultiphysicsCoupling.h / .cpp     # SPH fluid-structure interaction & ANCF coupling
│
└── Visualizations/                       # Tier 2: Interactive OpenGL / ImGui Chapter Apps
    ├── common/                           # Shared rendering & window host framework
    │   ├── glad/                         # OpenGL 3.3 loader
    │   ├── AppHost.h / .cpp              # GLFW window lifecycle, ImGui & ImPlot context
    │   ├── Camera.h / .cpp               # Unified 2D orthographic & 3D orbital camera
    │   ├── Renderer.h / .cpp             # Batched 2D/3D primitive & mesh shader renderer
    │   └── ChapterBase.h                 # Polymorphic base interface for all simulations
    ├── Ch5 Newton's Laws of Motion - Collisions/
    ├── Ch11 Rolling Torque and Angular Momentum - Rigid Body Inertia/
    ├── Ch11 Rolling Torque and Angular Momentum - Rigid Body Inertia Side-by-Side/
    ├── Ch12 Equilibrium and Elasticity - Deformable Mechanics Radial Strain Distribution in ANCF Tire/
    ├── Ch13 Gravity - Orbits/
    ├── Ch14 Fluids - Bernoulli/
    ├── Ch14 Fluids - Bowl of Cereals/
    ├── Ch14 Fluids - Navier Stokes Tank/
    ├── Ch14 Fluids - Navier Stokes Tank 2/
    ├── Ch14 Fluids - Wheeled Vehicle Fording SPH Water Basin/
    ├── Ch15 Oscillations/
    ├── Ch15 Oscillations - Double Pendulum/
    ├── Ch15 Oscillations - Vertical Spring Mass Oscillations/
    ├── Ch17 Waves II - sound/
    ├── Ch19 The Kinetic Theory of Gases - Aerodynamics/
    ├── Ch20 Entropy and the Second Law of Thermodynamics - 4 Stroke Otto Cycle Engine/
    └── Ch20 Entropy and the Second Law of Thermodynamics - Entropy/
```

---

## Prerequisites & Dependencies

### Linux (Ubuntu / Debian)
Install a C++17 compiler (`g++`), GNU Make, OpenGL development headers, and GLFW:

```bash
sudo apt update
sudo apt install -y build-essential g++ make libgl1-mesa-dev libglfw3-dev libxrandr-dev libxinerama-dev libxcursor-dev libxi-dev
```

*(Note: Dear ImGui v 1.93, ImPlot v 1.1, and GLAD sources are self-contained inside `Visualizations/common/`.)*

*(Note: libimgui.a and libimplot.a are available inside `Dependencies`, move them to `usr/lib/`.)*
---

## Hardware-Specific GLAD Regeneration (Important)

> **Note:** Because GPU drivers, OpenGL loader configurations, and system architectures vary across machines, the bundled GLAD files were generated for the author's specific hardware environment. If you encounter OpenGL loader or compilation/runtime issues on a different computer, **generate a fresh GLAD loader for your system** and replace the bundled files.

### Locations of GLAD Files in This Project
* **Source file:** `Visualizations/common/glad/glad.c`
* **Header files:** `Visualizations/common/glad/glad.h` (and `KHR/khrplatform.h`), plus the installed system copy at `/usr/include/dfsimulatorc++/glad/glad.h`

### Step-by-Step: Generate and Replace GLAD

1. **Generate GLAD via the Web Service or Python CLI:**
   * **Option A (Web Generator):** Open [https://dav1d.de](https://dav1d.de) in your browser and select:
     * **Language:** `C/C++`
     * **Specification:** `OpenGL`
     * **API (`gl`):** `Version 3.3` (or higher supported by your GPU)
     * **Profile:** `Core`
     * **Options:** Check **Generate a loader**
     * Click **Generate** and download/extract `glad.zip`.
   * **Option B (Python CLI):**
     ```bash
     pip install glad
     glad --generator=c --spec=gl --api="gl=3.3" --profile=core --out-path=glad_custom
     ```

2. **Replace the Local GLAD Files in `Visualizations/common/glad/`:**
   Copy your newly generated `glad.c`, `glad.h`, and `khrplatform.h` into the repository's common folder:
   ```bash
   cp glad_custom/src/glad.c Visualizations/common/glad/glad.c
   cp glad_custom/include/glad/glad.h Visualizations/common/glad/glad.h
   cp glad_custom/include/KHR/khrplatform.h Visualizations/common/glad/khrplatform.h
   ```
   *(Adjust `#include <KHR/khrplatform.h>` inside `glad.h` if your local layout places `khrplatform.h` alongside `glad.h` or under `KHR/`.)*

3. **Update the System-Installed Header in `/usr/include/dfsimulatorc++/glad/`:**
   Overwrite the installed header so Tier 2 Visualizations pick up your regenerated GLAD loader:
   ```bash
   sudo mkdir -p /usr/include/dfsimulatorc++/glad
   sudo cp Visualizations/common/glad/glad.h /usr/include/dfsimulatorc++/glad/glad.h
   ```

4. **Rebuild Your Visualization Chapter:**
   ```bash
   make clean && make -j$(nproc)
   ```

---
## Build & Installation

### 1. Build and Install Tier 1 (`libDFSimulatorC++.so`)
Navigate to `src/` to compile the shared physics library and install headers to `/usr/include/dfsimulatorc++/` and the shared object to `/usr/local/lib/`:

```bash
cd src
make -j\$(nproc)
sudo make install
sudo ldconfig
```

Verify the system-wide installation:
```bash
ls /usr/include/dfsimulatorc++/
ldconfig -p | grep libDFSimulatorC++
```

### 2. Build and Run a Tier 2 Visualization Chapter
Each simulation folder under `Visualizations/` links against `-lDFSimulatorC++`, `-lglfw`, and `-lGL`. To build and launch any chapter simulation (for example, the *Ch11 Side-by-Side Rolling Race*):

```bash
cd "../Visualizations/Ch11 Rolling Torque and Angular Momentum - Rigid Body Inertia Side-by-Side"
make -j\$(nproc)
./dfsimulatorC++
```
<img src="https://github.com/glanzkaiser/DFSimulatorC/blob/main/Images/inertia.png" width="51%">

---

## Demos / Examples

<img src="https://github.com/glanzkaiser/DFSimulatorC/blob/main/Images/4stroke.gif" width="60%">

<img src="https://github.com/glanzkaiser/DFSimulatorC/blob/main/Images/navierstokes.png" width="60%">

<img src="https://github.com/glanzkaiser/DFSimulatorC/blob/main/Images/collision.gif" width="60%">

<img src="https://github.com/glanzkaiser/DFSimulatorC/blob/main/Images/doublependulum.gif" width="60%">

<img src="https://github.com/glanzkaiser/DFSimulatorC/blob/main/Images/oscillations.gif" width="60%">

<img src="https://github.com/glanzkaiser/DFSimulatorC/blob/main/Images/Sound.gif" width="60%">

<img src="https://github.com/glanzkaiser/DFSimulatorC/blob/main/Images/Tsunami.gif" width="60%">


## Interactive Viewport Controls

| Input / Key | Action |
| :--- | :--- |
| **`Tab`** | Toggle between **2D Orthographic** and **3D Perspective** views |
| **`Space`** | Pause / Resume simulation time integration |
| **`T`** | Reset simulation state and ImPlot telemetry buffers |
| **`A` / `D`** | Apply external impulse / torque perturbation (module-dependent) |
| **Left Click (Viewport)** | Select rigid body to inspect/modify mass, velocity, and friction |
| **Right Drag / Scroll** | Orbit 3D camera / Zoom 2D & 3D viewport |

---


## The ~385-Page Companion Manual (`DFSimulatorC++.pdf`)

<a href="https://github.com/glanzkaiser/DFSimulatorC/main/DFSimulatorC++.pdf">DFSimulatorC++ Manual</a>

Included in the repository root, **`DFSimulatorC++.pdf`** serves both as a self-contained physics summary and the official developer reference for `DFSimulatorC++`:

1. **Part I — Analytical Physics & Derivations (Chapters 1–44):** Complete derivations, TikZ diagrams, worked examples, and master formula appendices covering Classical Mechanics, Gravitation, Fluids, Waves, Thermodynamics, Electromagnetism, Optics, Relativity, and Quantum/Nuclear Physics.
2. **Part II — Numerical Methods & Architecture Reference:** Detailed mathematical formulations of the symplectic, RK4, FVM, Navier–Stokes, SPH, and PGS solvers in `libDFSimulatorC++.so`, alongside full API tables and annotated C++17 source code listings.


## 🖥️ Test Environment & System Specifications

This project was compiled and tested on the following hardware and software environment:

| Component | Specification |
| :--- | :--- |
| **Operating System** | GFreya 1.8 (Linux Kernel `5.13.12` `x86_64`) |
| **Processor (CPU)** | Intel® Core™ i7-720QM @ 1.60 GHz (4 Cores, 8 Threads, 6 MB L3 Cache) |
| **Architecture** | `x86_64` (32-bit, 64-bit op-modes) |
| **Memory (RAM)** | 15 GiB |
| **Compiler** | GCC / `g++` 11.2.0 |
