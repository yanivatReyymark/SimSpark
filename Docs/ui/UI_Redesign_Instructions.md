# SimSpark — UI Redesign & Implementation Instructions

**Target:** Unreal Engine 5.8  
**UI Architecture:** UMG (`UUserWidget`), created and managed entirely in C++  
**Visual Reference:** Attached SimSpark UI concept image  
**Implementation Strategy:** Incremental, non-destructive UI modernization

## 1. Objective

Redesign the SimSpark user interface to closely match the attached visual reference while preserving all existing application functionality.

The attached image is the **authoritative visual design reference**, not merely an inspiration.

The goal is to reproduce its overall visual appearance, layout, visual hierarchy, proportions, typography, panel styling, colors, and interaction model as closely as practical.

Do not substitute a generic dashboard design or simplify the interface merely for implementation convenience.

The existing Unreal application is the **authoritative functional baseline**.

The redesign must improve presentation and interaction without breaking existing simulation capabilities.

## 2. Existing Architecture — Preserve

The application currently uses:

- Unreal Engine 5.8.
- C++-implemented `UUserWidget` classes.
- Programmatically constructed and managed UMG widget trees.
- No Widget Blueprints.
- A real-time 3D simulation viewport.

Continue using this architecture.

Do not introduce Widget Blueprints or replace the UI with Slate unless explicitly approved.

Before modifying the UI, inspect the existing implementation and identify all relevant widgets, controllers, simulation interfaces, event handlers, and dependencies.

Prefer reusing and refactoring existing components over replacing them.

## 3. Visual Design Requirements

Use the attached image as the primary reference.

### 3.1 Main Viewport

- The 3D terrain must remain visible behind the interface.
- The viewport should occupy the entire available application area.
- UI panels should overlay the viewport rather than permanently reduce its size.
- Maintain clear visibility of important entities, routes, and scenario events.

### 3.2 Visual Language

Implement a dark tactical UI with:

- Frosted-glass translucent panels.
- Dark blue/charcoal backgrounds.
- Subtle cyan/blue borders and highlights.
- Rounded panel corners.
- Consistent icons and typography.
- Clear selected, hovered, disabled, and warning states.
- Distinct blue, red, and neutral entity identities.
- Compact but readable information density.

Use actual background blur where practical. If blur significantly affects rendering performance, provide a configurable fallback using translucent panels without blur.

Do not sacrifice readability for transparency.

### 3.3 Main Navigation

Provide a persistent navigation rail with these workspaces:

1. Scenario
2. Entities
3. Plans
4. Run
5. Analysis
6. Settings

Switching workspaces changes the available tools and panels, **not the underlying 3D viewport**.

Workspace transitions should preserve the running simulation and existing application state.

### 3.4 Reference Layout

The image illustrates the desired arrangement of:

- Entity hierarchy
- Scenario management
- Minimap
- Camera/sensor viewport
- Event log
- Entity creation
- Entity plans
- Selected entity information
- Simulation playback controls
- Display layout management

Treat these as the target layout and visual hierarchy, but allow panels to be repositioned by the user.

Do not assume every illustrated feature already exists. Identify unimplemented capabilities and distinguish them from existing functionality.

## 4. Universal Panel System

Implement a reusable panel framework for auxiliary UI windows.

All applicable auxiliary panels must support four states.

### State 1 — Collapsed

The panel is closed except for a compact visible handle or icon at its docking edge.

Requirements:

- Minimal screen obstruction.
- The handle remains accessible.
- Clicking the handle opens the panel in Peek state.
- Panel contents and internal state are preserved.

### State 2 — Peek

The panel is partially open and displays a compact summary.

Requirements:

- Show essential information only.
- Avoid displaying the complete editing interface.
- Provide a clear control to expand to Docked Full.
- Allow collapsing again.
- Preserve current selection and context.

Peek content may differ between panel types.

Examples:

- Entities: selected entity and entity count.
- Event log: latest events and warning count.
- Sensor: compact preview.
- Scenario manager: current scenario name.

### State 3 — Docked Full

The complete panel is visible and attached to a screen edge.

Requirements:

- Display the full panel functionality.
- Support docking to permitted screen edges.
- Support resizing within configurable limits.
- Preserve the panel's internal UI state.
- Provide clear collapse and undock controls.
- Avoid placing controls outside the visible screen area.

### State 4 — Floating Full

The complete panel is detached from the edge.

Requirements:

- Draggable by its title bar.
- Resizable using appropriate edges or corners.
- Can overlap other floating panels.
- Can be brought to the foreground when selected.
- Can snap back to a permitted docking edge.
- Must remain accessible within the application viewport.
- Preserve full functionality and content.

### 4.1 State Transitions

The following transitions must be supported:

| From | User action | To |
|---|---|---|
| Collapsed | Click handle | Peek |
| Peek | Expand | Docked Full |
| Peek | Collapse | Collapsed |
| Docked Full | Collapse | Collapsed |
| Docked Full | Drag inward | Floating Full |
| Floating Full | Drag to docking zone | Docked Full |
| Floating Full | Collapse | Collapsed |
| Floating Full | Dock command | Docked Full |

Provide a clear way to move from Collapsed or Peek to a full panel without losing context.

### 4.2 Dragging and Docking

- Dragging a docked panel inward should detach it after a configurable movement threshold.
- Display a visual docking preview when approaching a valid edge.
- Snap only when the pointer is released inside a valid docking zone.
- Avoid accidental undocking during normal interactions.
- Prevent panels from becoming permanently inaccessible.
- Use smooth transitions without interfering with viewport interaction.

### 4.3 Resizing

- Floating panels must support interactive resizing.
- Docked panels must support resizing where appropriate.
- Define minimum and maximum dimensions for each panel type.
- Reflow internal content when resized.
- Avoid clipping critical controls.
- Maintain usability across supported screen resolutions and DPI scales.

### 4.4 Panel State Preservation

Changing panel states must not reset:

- Selected entities.
- Scroll position where practical.
- Active tabs.
- Form contents.
- Selected routes or waypoints.
- Current sensor selection.
- Relevant editor state.

A panel should not recreate or reset its functional state unnecessarily during visual transitions.

## 5. Saved Workspace Layouts

Implement a layout management system.

Users must be able to:

- Save the current arrangement.
- Load a saved arrangement.
- Rename layouts.
- Delete user-created layouts.
- Restore the default layout.

A saved layout should contain:

- Active workspace.
- Visible panels.
- Each panel's state.
- Docking edge.
- Floating position.
- Panel dimensions.
- Z-order where relevant.
- Selected tabs and display preferences where appropriate.

Layouts must persist between application launches.

Store layouts separately from simulation scenario data unless there is an explicit reason to associate them.

Support a default layout and allow multiple user-defined presets.

When restoring layouts, validate positions and sizes against the current viewport dimensions and DPI scaling. Recover gracefully when the display resolution has changed.

## 6. Simulation Controls

Provide a persistent playback control bar inspired by the reference image.

It should include, as supported by the existing application:

- Play / Resume
- Pause
- Stop / Reset
- Simulation time
- Simulation speed / time scale
- Relevant run status

Preserve existing playback behavior and time-control semantics.

The bar must remain accessible across workspaces.

Do not duplicate or replace existing simulation logic merely to implement the new control bar.

## 7. Preserve Existing Functional Capabilities

The current Unreal implementation must remain the functional baseline.

Based on the existing application screenshots, the following capabilities require particular attention:

| Existing capability | Required treatment |
|---|---|
| Entity selection and Next navigation | Preserve and integrate into the new Entities UI |
| Simulation Play, Pause, Stop/Reset | Preserve exact behavior |
| Simulation time and speed controls | Preserve |
| Entity latitude, longitude, altitude, heading and speed | Preserve |
| Entity status and obstacle/blocking diagnostics | Preserve |
| Route editing | Preserve |
| Waypoint selection and dragging | Preserve |
| Waypoint coordinate editing | Preserve |
| Waypoint Apply and Delete | Preserve |
| Route points table | Preserve |
| NavMesh path display and obstacle toggles | Preserve |
| Scenario Save and Load | Preserve |
| Focus on selected entity | Preserve |
| Existing API/network/simulation integration | Preserve |

This list is based on visible functionality and may not be exhaustive.

**Inspect the codebase to establish the complete functional inventory before implementation.**

Do not delete, disable, or silently change existing behavior.

If a feature cannot immediately be integrated into the redesigned UI, keep it accessible through an interim UI until the replacement is fully functional.

## 8. Entity and Route Editing

Entity and waypoint editing must remain tightly integrated with the 3D viewport.

Requirements:

- Selecting an entity in the viewport updates the relevant UI.
- Selecting an entity in the UI focuses or highlights it as supported by existing behavior.
- Route and waypoint editing must continue to work in the viewport.
- Waypoint editors should use floating panels positioned near the relevant context when practical.
- Floating editors must not unnecessarily obscure the selected waypoint.
- Preserve existing coordinate formats, validation, and Apply/Delete semantics.
- Maintain correct mouse interaction between UMG and the 3D viewport.

Do not let new draggable panels intercept mouse input intended for terrain navigation or waypoint manipulation.

## 9. Event Log and Sensor Panels

The target design includes a color-coded event log and sensor viewport.

Where functionality already exists, integrate it.

Where it does not, create the necessary UI structure without inventing simulation data or claiming unsupported functionality.

The event log should support:

- Timestamp
- Event type
- Entity identity
- Side/affiliation
- Severity or category where available
- Filtering

Use blue, red, and neutral visual indicators where relevant.

The sensor panel should support selecting an available camera or sensor and displaying its live output when the underlying functionality is available.

## 10. Hebrew and English Support

Design the UI for both Hebrew and English.

Requirements:

- Correct RTL layout and alignment for Hebrew.
- LTR support for English.
- Consistent treatment of numeric values, coordinates, timestamps, and technical identifiers.
- No hardcoded text embedded in decorative images.
- Text should remain editable and localizable.
- Avoid layout breakage when switching languages.

Use the Hebrew reference image as the initial visual target.

## 11. C++ Implementation Guidelines

Create a reusable architecture rather than hardcoding each screen independently.

Suggested responsibilities:

- A main UI shell responsible for navigation and workspace selection.
- A reusable panel/drawer base class.
- A panel state controller.
- A docking and dragging manager.
- A layout persistence manager.
- A centralized UI theme/style configuration.
- Specialized widgets for entities, scenarios, routes, sensors, events, and playback.

These are architectural responsibilities, not mandatory class names.

Review the existing code before deciding whether new classes are necessary.

Keep simulation/business logic separate from presentation logic.

Prefer shared configuration for:

- Colors
- Fonts
- Panel opacity
- Blur strength
- Border styling
- Spacing
- Panel dimensions
- Animation timing
- Docking thresholds

Where practical, make these values adjustable without recompiling C++.

Avoid unnecessary dependencies and do not introduce new UI frameworks.

## 12. Implementation Sequence

Do not attempt to replace the entire UI in one step.

### Phase 0 — Baseline Audit

Before changing code:

1. Inspect the existing UI architecture.
2. Identify current functionality and event bindings.
3. Identify dependencies on existing widgets.
4. Document potential regression risks.
5. Confirm a working baseline build.
6. Ensure changes can be reverted using version control.

Deliver a short implementation plan.

### Phase 1 — UI Shell and Visual System

Implement:

- Main navigation rail.
- Dark translucent panel styling.
- Reusable panel headers.
- Centralized visual configuration.
- Persistent playback bar.

Keep all existing functionality accessible.

### Phase 2 — Universal Panel Behavior

Implement and test:

- Collapsed
- Peek
- Docked Full
- Floating Full
- Dragging
- Docking
- Resizing
- Focus and Z-order
- Saved layouts

Validate the framework using one representative panel before migrating all panels.

### Phase 3 — Functional Migration

Gradually migrate:

1. Entity selection and status.
2. Route and waypoint editing.
3. Scenario management.
4. Simulation controls.
5. Other implemented panels.

At each step, verify functional equivalence with the original implementation.

### Phase 4 — Additional UI Modules

Add the remaining panels illustrated in the design, subject to the actual availability of their underlying functionality.

Do not implement unrelated simulation capabilities merely because they appear in the concept image.

### Phase 5 — Visual Refinement

Compare screenshots of the running Unreal application with the original reference.

Refine:

- Panel dimensions and positions.
- Visual hierarchy.
- Colors and transparency.
- Typography.
- Icons.
- Spacing.
- Borders.
- Selected and hover states.
- RTL behavior.

Use the original image as the comparison reference throughout this phase.

## 13. Acceptance Criteria

The redesign is acceptable when:

- The UI closely resembles the attached reference.
- The 3D viewport remains the central visual element.
- Existing functional capabilities remain operational.
- All applicable panels support the four defined states.
- Dragging, docking, resizing, and state transitions work reliably.
- Saved layouts persist and restore correctly.
- Hebrew RTL rendering is usable and consistent.
- Simulation controls remain accessible.
- UI interactions do not interfere with 3D viewport interactions.
- Performance remains acceptable under representative simulation workloads.
- The application builds and runs without new critical warnings or errors.

Visual similarity and functional correctness are **separate acceptance criteria**. Passing one does not imply passing the other.

## 14. Instructions for Claude Code

**Start with Phase 0 only.**

Do not immediately rewrite the application.

First:

1. Inspect the current Unreal C++ project.
2. Identify the existing UMG architecture and relevant classes.
3. Inventory implemented functionality.
4. Identify reusable code and regression risks.
5. Propose the smallest practical implementation plan.
6. Identify any architectural constraints that could affect the requested design.

Present the findings and proposed implementation sequence for approval before modifying the UI.

During implementation:

- Make incremental, reviewable changes.
- Preserve the existing simulation behavior.
- Compile and test after meaningful changes.
- Do not claim a feature works without verification.
- Do not treat the reference image as evidence that a capability already exists.
- Do not use the approximate Figma recreation as the visual source of truth.

**Primary principle: Change the UI presentation and interaction framework, not the working simulation engine.**