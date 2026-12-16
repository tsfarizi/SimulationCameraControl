# SimulationCameraControl

Simulation-style camera control plugin for Unreal Engine 5. It provides a spring-arm camera pawn with smoothed zoom-to-cursor, orbit, pan, edge pan, cursor-anchored drag pan, terrain height clamping, and click selection through `ISelectableInterface`. Input bindings are generated at runtime from C++ action specs and Enhanced Input, so a pawn works without hand-authored Input Action / Input Mapping Context assets.

## Scope and Boundaries

**In scope**

- `ABaseSimulationCameraControl`: `APawn` owning a scene root, spring arm, camera, and an automatically created edge-pan component.
- `ASimulationCameraController`: `APlayerController` that sets the mouse/input mode, builds and registers the camera's Enhanced Input mapping context, binds actions, and dispatches selection clicks.
- Input components that contribute action specs and handle Enhanced Input values:
  - `UCameraMovementComponent` (zoom, orbit, keyboard pan, orbit/pan modifiers)
  - `UCameraDragPanComponent` (middle-mouse drag modifier + drag action)
- `UCameraEdgePanComponent`: ticks independently and emits pan input near viewport edges.
- `UCameraInputBindings` / `CameraInputDefaults`: designer-editable action/key specs and hard-coded fallback defaults used to build a transient `UInputMappingContext`.
- `ISelectableInterface`: Blueprint-native selection events for actors clicked in the world.
- `SimulationCameraControlEditor` module: an editor-only `UFactory` that creates a `UCameraInputBindings` asset pre-populated with the default actions.

**Out of scope / not provided by this plugin**

- Gameplay camera policy and authoritative tuning values. In ProjectForge, `GDD/01-bibles/camera.md` declares itself the owner of camera numbers and policy and states that `SimulationCameraControl` is an implementation that must be corrected if it diverges. See [Authority and Configuration](#authority-and-configuration).
- UI hit-testing / modal-input guarding. Clicks can still reach `HandleInteractionClick` while the cursor is over UI; ProjectForge actors currently guard themselves via `UInputGuardSubsystem::IsPointerOverBlockingUI()` inside `OnSelected_Implementation()`.
- Hover dispatch for `ISelectableInterface`. `OnHovered` and `OnDeselected` are declared on the interface, but no call site exists in the plugin source. ProjectForge's `AWeaponView`, for example, uses `NotifyActorBeginCursorOver` / `NotifyActorEndCursorOver` instead.
- Camera occlusion fading/dithering, fixed FOV enforcement, yaw snapping, or spring-arm collision sweeps. The spring arm has `bDoCollisionTest = false`; terrain clamping moves the pawn, not the camera component.

This plugin is one of three plugin submodules in ProjectForge (`.gitmodules`: `SimulationCameraControl`, `GridSystem`, `BuildingSystem`). The host project enables it in `ProjectForge.uproject` and links the runtime module `BaseSimulationCameraControl` from `ProjectForge`, `ProjectForgeInteraction`, and `ProjectForgePresentation`.

## Requirements and Dependencies

- Unreal Engine 5 with the **EnhancedInput** plugin enabled. `SimulationCameraControl.uplugin` declares `EnhancedInput` as a plugin dependency, and the host `Config/DefaultInput.ini` selects `EnhancedInputComponent` / `EnhancedPlayerInput` as defaults.
- ProjectForge uses engine association `5.9` in `ProjectForge.uproject`; the plugin descriptor itself has no `EngineVersion` field.
- Runtime module `BaseSimulationCameraControl` public dependencies: `Core`, `CoreUObject`, `Engine`, `EnhancedInput`, `GameplayTags`. Private dependency: `InputCore`.
  - `GameplayTags` is declared in `BaseSimulationCameraControl.Build.cs` but no Gameplay Tag API is referenced in the plugin source at this baseline.
- Editor module `SimulationCameraControlEditor` private dependencies: `Core`, `CoreUObject`, `Engine`, `UnrealEd`, `AssetTools`, `BaseSimulationCameraControl`.
- Host modules that include plugin headers must add `BaseSimulationCameraControl` to their `Build.cs` dependencies (already done for `ProjectForge`, `ProjectForgeInteraction`, and `ProjectForgePresentation`).

## Modules and Source Layout

```text
Plugins/SimulationCameraControl/
├── SimulationCameraControl.uplugin
└── Source/
    ├── BaseSimulationCameraControl/              (Runtime, LoadingPhase: Default)
    │   ├── BaseSimulationCameraControl.Build.cs
    │   ├── Public/
    │   │   ├── Core/BaseSimulationCameraControl.h
    │   │   ├── Core/SimulationCameraController.h
    │   │   ├── Components/CameraInputComponent.h
    │   │   ├── Components/CameraMovementComponent.h
    │   │   ├── Components/CameraDragPanComponent.h
    │   │   ├── Components/CameraEdgePanComponent.h
    │   │   ├── Input/CameraInputBindings.h
    │   │   ├── Input/CameraInputDefaults.h
    │   │   └── Interfaces/ISelectableInterface.h
    │   └── Private/
    │       ├── Core/BaseSimulationCameraControl.cpp
    │       ├── Core/BaseSimulationCameraControl_Movement.cpp
    │       ├── Core/BaseSimulationCameraControl_Focus.cpp
    │       ├── Core/BaseSimulationCameraControl_Internal.h
    │       ├── Core/SimulationCameraController.cpp
    │       ├── Components/CameraInputComponent.cpp
    │       ├── Components/CameraMovementComponent.cpp
    │       ├── Components/CameraDragPanComponent.cpp
    │       ├── Components/CameraEdgePanComponent.cpp
    │       ├── Input/CameraInputBindings.cpp
    │       ├── Input/CameraInputDefaults.cpp
    │       └── Module/BaseSimulationCameraControlModule.{h,cpp}
    └── SimulationCameraControlEditor/             (Editor, LoadingPhase: Default)
        ├── SimulationCameraControlEditor.Build.cs
        └── Private/
            ├── CameraInputBindingsFactory.{h,cpp}
            └── SimulationCameraControlEditorModule.cpp
```

`BaseSimulationCameraControl.Build.cs` adds `Public/Core`, `Public/Components`, `Public/Input`, and `Public/Interfaces` to the public include paths, so headers can be included by basename (e.g. `#include "BaseSimulationCameraControl.h"`, `#include "ISelectableInterface.h"`), as the host project does.

## Core Concepts and Runtime Flow

### Roles and ownership

- **Pawn (`ABaseSimulationCameraControl`)** owns the camera rig, target values, smoothing, focus cache, zoom-to-cursor math, pan math, drag-pan state, and terrain clamp. In its constructor it creates:
  - `SceneRoot` as root,
  - `SpringArm` attached to `SceneRoot` with `bDoCollisionTest = false`, `bEnableCameraLag = false`, initial `TargetArmLength = 1200.0f`, initial relative rotation `(-60, 0, 0)`,
  - `Camera` attached to `SpringArm` with `bUsePawnControlRotation = false`,
  - `EdgePanComponent` (`UCameraEdgePanComponent`, subobject name `CameraEdgePan`) created by default.
  - Controller rotation pitch/yaw/roll is disabled and `AutoPossessPlayer = EAutoReceiveInput::Player0`.
  - It does **not** create `UCameraMovementComponent` or `UCameraDragPanComponent`; those must be added by a Blueprint subclass or C++ subclass (both are `BlueprintSpawnableComponent`).
- **Controller (`ASimulationCameraController`)** owns mouse/input mode setup, Enhanced Input mapping-context lifecycle, action binding, and click selection. Set it as the game mode's `PlayerControllerClass` or possess the camera pawn with it.
- **Input components (`UCameraInputComponent` subclasses)** declare actions via `GetActionSpecs()` and consume values via `HandleAction(ActionName, Value)`. The controller binds by matching action name to a component whose spec list contains that name.
- **Edge-pan component** is not a `UCameraInputComponent`; it does not contribute Enhanced Input actions. It ticks on its own and broadcasts pan input through `OnEdgePanInput`.

### Input setup and binding flow

1. `ASimulationCameraController::OnPossess` enables the mouse cursor/click/over events, applies `FInputModeGameAndUI` (`SetHideCursorDuringCapture(false)`, mouse lock `DoNotLock`), and calls `SetupCameraInput()`.
2. `SetupCameraInput()`:
   - requires a possessed pawn, a local player, and the Enhanced Input local player subsystem;
   - gathers all `UCameraInputComponent` components on the pawn and appends specs from those with `bInputEnabled == true`;
   - appends the controller-owned action `IA_Click` (`Boolean`, default key `LeftMouseButton`);
   - returns early if the pawn has **no** `UCameraInputComponent` at all (the appended `IA_Click` ensures the spec list is non-empty once at least one component exists);
   - removes any previous context, then uses `InputBindingsOverride` if assigned; otherwise creates a transient `UCameraInputBindings` on the pawn populated with the collected specs;
   - builds a transient `UInputMappingContext` with the pawn as outer and adds it via `AddMappingContext(..., InputMappingPriority)`;
   - if the pawn has an `UEnhancedInputComponent`, calls `BindActionsToEnhancedInput`.
3. `ABaseSimulationCameraControl::SetupPlayerInputComponent` also calls `BindActionsToEnhancedInput` when the input component is a `UEnhancedInputComponent` and the controller is an `ASimulationCameraController`, covering the order in which input setup and possession can occur.
4. `BindActionsToEnhancedInput`:
   - has a guard that returns early if any existing action-event binding matches the first mapping's action;
   - binds `IA_Click` on `ETriggerEvent::Started` to `HandleInteractionClick`;
   - for each other action, finds the first `UCameraInputComponent` with `bInputEnabled && HandlesAction(ActionName)`, binds `Triggered` to `HandleAction(ActionName, Value)`, and for `Boolean` actions also binds `Completed` (needed so modifier release clears its flag);
   - logs a warning when no component handles an action.
5. In `ABaseSimulationCameraControl::BeginPlay`, components already present on the pawn are wired to pawn functions:
   - `UCameraMovementComponent::OnZoomInput` → `Zoom`
   - `OnOrbitInput` → `Orbit`
   - `OnPanInput` → `Pan`
   - `UCameraDragPanComponent::OnDragModifierInput` → `SetDragPanActive`
   - `UCameraEdgePanComponent::OnEdgePanInput` → `Pan`
   - Components added after `BeginPlay` are not auto-bound by this loop.
6. In `BeginPlay`, `MinPitch`/`MaxPitch` are swapped with a warning if `MinPitch > MaxPitch`; the initial spring-arm length is clamped to `[MinArmLength, MaxArmLength]`, and target arm/rotation/actor location are initialized from the pawn.

When the pawn is unpossessed, `ASimulationCameraController::OnUnPossess` calls `ClearCameraInput()` before `Super::OnUnPossess()`, which removes the active mapping context and clears `ActiveContext`.

### Movement, zoom, focus, and selection behavior

- **Zoom (`Zoom` / `ApplyZoom`)**
  - Direction is `bInvertZoom ? -AxisValue : AxisValue`. Desired arm length is `Clamp(TargetArmLength - Direction * ZoomStep, MinArmLength, MaxArmLength)`; it accumulates from the pending target, not the currently displayed arm length, so consecutive wheel steps sum.
  - Focus point comes from `GetStableFocusPoint()`: cursor raycast via `GetHitResultUnderCursor(ECC_Visibility, false)`; if no blocking hit, fallback deprojects the cursor ray onto the horizontal plane `Z = GroundZ` and accepts intersections within `RayLength`. A cached focus point (`LastValidHitLocation`) is initialized on first use and updated only when a new valid sample is within `JumpThreshold` of the cached point.
  - `ApplyZoom` keeps the pawn's Z, moves the pawn so the camera travels along the camera-to-focus ray by the arm delta, sets `TargetArmLength` and `TargetActorLocation`, and marks `bZoomTweenActive`. If the new desired arm equals the currently displayed arm, it cancels the zoom tween and resets `TargetActorLocation` to the current pawn location. When `bDebug` is true, `ApplyZoom` draws debug lines from camera and new camera location to the focus point (`BaseSimulationCameraControl_Movement.cpp:294-298`).
  - In `Tick`, arm length interpolates with `FInterpTo(..., ZoomInterpSpeed)` when `bSmoothZoom`, otherwise snaps; anchor translation converges with `VInterpTo(..., ZoomInterpSpeed)` while a smooth zoom tween is active. `Tick` itself does not draw debug geometry.
  - During cursor sampling, `GetCursorWorldPoint` draws debug geometry when `bDebug` is true: a green debug sphere on a cursor trace hit (`BaseSimulationCameraControl_Focus.cpp:25-28`), and a yellow debug line plus sphere on the fallback plane intersection (`BaseSimulationCameraControl_Focus.cpp:86-90`).
- **Orbit (`Orbit`)**
  - Adds `AxisValue.X * OrbitYawSpeed * DeltaSeconds` to target yaw and `AxisValue.Y * OrbitPitchSpeed * DeltaSeconds` to target pitch, clamps pitch to `[MinPitch, MaxPitch]`, and zeros roll.
  - `Tick` uses `RInterpTo(..., OrbitInterpSpeed)` when `bSmoothOrbit`, clamping pitch after interpolation and forcing roll to zero; otherwise it snaps. Yaw is not clamped.
- **Pan (`Pan`)**
  - Ignored while a cursor drag-pan is active.
  - Computes horizontal forward from `SpringArm->GetForwardVector()` (Z zeroed) and right as `Cross(Up, Forward)`. Movement is `(Forward * AxisValue.Y + Right * AxisValue.X) * PanSpeed * DeltaSeconds`, with Z zeroed, accumulated into `TargetActorLocation`.
  - Does not change pitch or yaw. Shifts the cached focus by the movement delta and refreshes it from the cursor when available.
  - `Tick` interpolates actor location toward `TargetActorLocation` with `VInterpTo(..., PanInterpSpeed)` when `bSmoothPan`, otherwise snaps; Z is preserved from the current actor location.
- **Cursor-anchored drag pan**
  - `UCameraDragPanComponent` handles `IA_Drag_Modifier`: it sets `bIsDragActive` and broadcasts `OnDragModifierInput`, which the pawn receives in `SetDragPanActive`.
  - On `true`, the pawn refuses if it has the actor tag `BlockCameraDragPan`; otherwise it captures the cursor world point (same trace/fallback as focus) into `DragAnchorWorld` and sets `bIsDragPanning`. Repeated `true` notifications while already panning are ignored.
  - While panning, `Tick` calls `UpdateDragPan`: if the pawn has tag `BlockCameraDragPan`, panning is cancelled; otherwise the cursor world point is sampled, `Delta = DragAnchorWorld - CursorWorld` (Z zeroed) is added to the current actor location, and `TargetActorLocation`/focus cache are updated. `SetDragPanActive(false)` ends the drag.
  - `UCameraDragPanComponent` also handles `IA_Drag_Pan` (when its own `bIsDragActive` is true) and broadcasts `OnDragPanInput` with `InvertAxis` and `PanSpeedMultiplier` applied. The pawn does **not** bind `OnDragPanInput`; subscribers can bind it separately.
- **Edge pan**
  - `UCameraEdgePanComponent` ticks on its own, resolves the owning pawn's `APlayerController` (cached and re-resolved if stale), requires `EdgeThreshold > 0`, reads viewport size and mouse position.
  - `ComputeEdgeAxis` ramps linearly from 0 at the zone boundary to 1 at the viewport edge. X uses left negative / right positive when `bEnableEdgePanX`; Y is inverted so the top edge drives forward (positive `Pan` Y axis) and the bottom edge drives backward when `bEnableEdgePanY`.
  - Broadcasts `OnEdgePanInput(PanDelta * EdgePanSpeed)` only when non-zero; the pawn's `Pan` applies `PanSpeed * DeltaSeconds` on top, so the effective speed is multiplied by `EdgePanSpeed`.
- **Terrain clamp**
  - In `Tick`, after smoothing, if `bEnableGroundClamp` is true, a line trace runs from `pawn + GroundTraceUpOffset` down to `pawn - GroundTraceDownDistance` on `GroundTraceChannel` (ignoring self). On a hit, if the pawn Z is below `GroundHit.ImpactPoint.Z + MinAltitudeAboveGround` (`BaseSimulationCameraControl.cpp:209`), the pawn Z is raised to that value and `TargetActorLocation.Z` is updated. No clamp occurs if the trace misses.
- **Selection click**
  - `HandleInteractionClick` raycasts under the cursor with `InteractionTraceChannel` (no complex trace). If the hit actor implements `USelectableInterface`, it calls `ISelectableInterface::Execute_OnSelected(HitActor)`. It does not dispatch `OnHovered` or `OnDeselected`, and performs no UI blocking check.

## Public API Reference

### Classes and types

| Type | Base / kind | Responsibility |
|---|---|---|
| `ABaseSimulationCameraControl` | `APawn` (`Blueprintable`) | Camera pawn: spring arm/camera rig, zoom/orbit/pan/drag/edge-pan/terrain clamp, focus cache, component delegate wiring |
| `ASimulationCameraController` | `APlayerController` | Input mode setup, Enhanced Input context build/registration/clear, action binding, click selection |
| `UCameraInputComponent` | `UActorComponent` (abstract, Blueprintable) | Base for action-spec providers/handlers (`GetActionSpecs`, `HandleAction`, `HandlesAction`, `bInputEnabled`) |
| `UCameraMovementComponent` | `UCameraInputComponent` | Handles zoom/orbit/pan actions and modifiers; broadcasts input delegates |
| `UCameraDragPanComponent` | `UCameraInputComponent` | Handles drag modifier and drag pan actions; broadcasts delegates |
| `UCameraEdgePanComponent` | `UActorComponent` | Ticks cursor edge proximity and broadcasts pan input |
| `UCameraInputBindings` | `UDataAsset` | Editable action/key specs; builds a transient `UInputMappingContext` |
| `FCameraInputKeySpec` | `USTRUCT` | One key mapping: `FKey Key`, `FName Axis`, `bool bNegate` |
| `FCameraInputActionSpec` | `USTRUCT` | One action: `FName ActionName`, `EInputActionValueType ValueType`, `TArray<FCameraInputKeySpec> DefaultKeys` |
| `ISelectableInterface` | `UINTERFACE` + native interface | `OnSelected`, `OnHovered`, `OnDeselected` Blueprint-native events |
| `UCameraInputBindingsFactory` | `UFactory` (editor module) | Creates a `UCameraInputBindings` asset and calls `PopulateDefaultActions()` |

### `ABaseSimulationCameraControl`

| Member | Signature / type | Notes |
|---|---|---|
| `SetInputEnabled` | `UFUNCTION(BlueprintCallable) void SetInputEnabled(bool bInEnabled)` | Sets pawn `bInputEnabled`; gates `Zoom`, `Orbit`, `Pan` (including edge-pan calls into `Pan`) but not drag pan or selection clicks |
| `SetDragPanActive` | `UFUNCTION() void SetDragPanActive(bool bActive)` | C++-callable (not marked `BlueprintCallable`); starts/stops cursor drag pan, honors `BlockCameraDragPan` tag |
| `Zoom` | `UFUNCTION(BlueprintCallable) void Zoom(float AxisValue)` | Signed wheel/axis input; accumulates on target arm length |
| `Orbit` | `UFUNCTION(BlueprintCallable) void Orbit(FVector2D AxisValue)` | X = yaw, Y = pitch |
| `Pan` | `UFUNCTION(BlueprintCallable) void Pan(FVector2D AxisValue)` | X = right, Y = forward; ignored while drag-panning |
| `BeginPlay`, `Tick`, `SetupPlayerInputComponent` | `APawn` overrides | Initialization, smoothing/clamp, controller binding |

### `ASimulationCameraController`

| Member | Signature / type | Notes |
|---|---|---|
| `SetupCameraInput` | `UFUNCTION(BlueprintCallable) void SetupCameraInput()` | Rebuilds and registers the mapping context; call again after changing input components/override or component `bInputEnabled` |
| `ClearCameraInput` | `UFUNCTION(BlueprintCallable) void ClearCameraInput()` | Removes the active mapping context and clears `ActiveContext` |
| `BindActionsToEnhancedInput` | `UFUNCTION(BlueprintCallable) void BindActionsToEnhancedInput(UEnhancedInputComponent* EIC)` | Binds current context's actions to the pawn/controller; requires `ActiveContext` |
| `HandleInteractionClick` | `UFUNCTION(BlueprintCallable) void HandleInteractionClick()` | Cursor raycast + `OnSelected` dispatch; safe to call from Blueprint |
| `InputBindingsOverride` | `TObjectPtr<UCameraInputBindings>` (`EditAnywhere, BlueprintReadWrite`) | When set, replaces the generated action list entirely (including `IA_Click`) |
| `InputMappingPriority` | `int32` (`EditAnywhere, BlueprintReadWrite`, default `0`, clamp min `0`) | Passed to `AddMappingContext`; `UCameraInputBindings::MappingPriority` is currently not read by the controller |
| `InteractionTraceChannel` | `TEnumAsByte<ECollisionChannel>` (`EditDefaultsOnly, BlueprintReadOnly`, default `ECC_Visibility`) | Trace channel for `HandleInteractionClick` |

### Input components and defaults

| Member | Signature / default | Notes |
|---|---|---|
| `UCameraInputComponent::GetActionSpecs` | `BlueprintNativeEvent TArray<FCameraInputActionSpec> GetActionSpecs() const` | Default returns empty; override per component |
| `UCameraInputComponent::HandleAction` | `BlueprintNativeEvent void HandleAction(FName ActionName, const FInputActionValue& Value)` | Default no-op |
| `UCameraInputComponent::HandlesAction` | `bool HandlesAction(FName ActionName) const` | C++ helper: scans `GetActionSpecs()` for matching `ActionName` |
| `UCameraInputComponent::bInputEnabled` | `bool`, `EditAnywhere, BlueprintReadWrite`, default `true` | Read during input setup and binding; affects which specs/handlers are used |
| `UCameraMovementComponent` delegates | `OnZoomInput(float)`, `OnOrbitInput(FVector2D)`, `OnPanInput(FVector2D)`, `OnOrbitModifierInput(bool)`, `OnPanModifierInput(bool)` | Dynamic multicast delegates |
| `UCameraDragPanComponent` delegates / properties | `OnDragPanInput(FVector2D)`, `OnDragModifierInput(bool)`; `PanSpeedMultiplier = 1.0f`, `InvertAxis = (-1, -1)` | `InvertAxis` and multiplier applied when broadcasting `OnDragPanInput`; drag state is private `bIsDragActive` |
| `UCameraEdgePanComponent` properties | `EdgeThreshold = 10.0f`, `EdgePanSpeed = 1.0f`, `bEnableEdgePanX = true`, `bEnableEdgePanY = true` | All `EditDefaultsOnly, BlueprintReadOnly`; `OnEdgePanInput(FVector2D)` delegate |
| `UCameraInputBindings::BuildContext` | `UFUNCTION(BlueprintCallable) UInputMappingContext* BuildContext(UObject* Outer) const` | Builds transient IMC + transient `UInputAction`s; deduplicates by `ActionName` (first wins); falls back outer to the bindings object if `Outer` is null |
| `UCameraInputBindings::PopulateDefaultActions` | `UFUNCTION(BlueprintCallable, CallInEditor) void PopulateDefaultActions()` | Resets `Actions` to the 5 built-in specs |
| `CameraInputDefaults::GetDefaultActionSpecs` | `TArray<FCameraInputActionSpec> GetDefaultActionSpecs()` | Hard-coded fallback specs matching `PopulateDefaultActions()` |
| `CameraInputDefaults::MakeDefaultContext` | `UInputMappingContext* MakeDefaultContext(UObject* Outer)` | Public utility that builds a transient IMC from the 5 defaults; outer falls back to the transient package; currently has no call site in the plugin |

**Key spec semantics in `BuildContext`**

- For `Boolean` and `Axis1D` actions, `Axis` is ignored and `bNegate` adds a `UInputModifierNegate`.
- For `Axis2D` / `Axis3D` actions, `Axis` selects a `FInputModifierSwizzleAxis`: `X`/`XNeg` → none, `Y`/`YNeg` → `YXZ`, `Z`/`ZNeg` → `YZX`; unknown axis values fall through to no swizzle. Negation is applied only by a separate `UInputModifierNegate` when `bNegate == true` (`XNeg`/`YNeg`/`ZNeg` alone do not negate).
- Invalid `FKey`s and specs with `ActionName == NAME_None` are skipped; duplicate action names after the first are skipped.

### Default input actions

`CameraInputDefaults::GetDefaultActionSpecs()` and `UCameraInputBindings::PopulateDefaultActions()` contain the same five movement actions:

| Action | Value type | Default key(s) | Produced by | Consumed by |
|---|---|---|---|---|
| `IA_Zoom` | `Axis1D` | `MouseWheelAxis` (`X`) | Movement defaults | `UCameraMovementComponent` → `OnZoomInput` → `Zoom` |
| `IA_Orbit` | `Axis2D` | `Mouse2D` (`X`) | Movement defaults | `UCameraMovementComponent` (only while orbit modifier flag is down) → `OnOrbitInput` → `Orbit` |
| `IA_Orbit_Modifier` | `Boolean` | `RightMouseButton` | Movement defaults | `UCameraMovementComponent` sets `bIsOrbitModifierDown` |
| `IA_Pan` | `Axis2D` | `W` (`Y`), `S` (`Y`, negate), `D` (`X`), `A` (`X`, negate) | Movement defaults | `UCameraMovementComponent` → `OnPanInput` → `Pan` |
| `IA_Pan_Modifier` | `Boolean` | `MiddleMouseButton` | Movement defaults | `UCameraMovementComponent` sets `bIsPanModifierDown` |
| `IA_Drag_Modifier` | `Boolean` | `MiddleMouseButton` | `UCameraDragPanComponent` | `UCameraDragPanComponent` sets `bIsDragActive` → `OnDragModifierInput` → `SetDragPanActive` |
| `IA_Drag_Pan` | `Axis2D` | `Mouse2D` (`X`) | `UCameraDragPanComponent` | `UCameraDragPanComponent` → `OnDragPanInput` (not bound to the pawn by default) |
| `IA_Click` | `Boolean` | `LeftMouseButton` | `ASimulationCameraController::SetupCameraInput` (appended last) | Controller `Started` → `HandleInteractionClick` |

Notes on the defaults:

- **Baseline commit note:** these defaults are verified at submodule commit `9df7a9e` (`9df7a9e250ab4500f00a62317aad01bcd438df22`), which is also the commit recorded by the host gitlink.
- With both movement and drag components present, `MiddleMouseButton` is mapped to both `IA_Pan_Modifier` and `IA_Drag_Modifier`.
- `IA_Pan_Modifier` handling in `UCameraMovementComponent::HandleAction_Implementation` (`CameraMovementComponent.cpp:54-67`): the component classifies input with `bIsKeyInput = FMath::Abs(AxisValue.X) >= 0.5f || FMath::Abs(AxisValue.Y) >= 0.5f`.
  - If `bIsKeyInput` is true (either axis is ≥ `0.5` in absolute value), `OnPanInput` is always broadcast with `AxisValue` unchanged, regardless of `IA_Pan_Modifier`.
  - If `bIsKeyInput` is false, input is broadcast as the negated vector `(-AxisValue.X, -AxisValue.Y)` when `bIsPanModifierDown` is true, and is discarded (not broadcast) when `bIsPanModifierDown` is false.
- `UCameraMovementComponent::HandleAction` validates value types (`IA_Zoom` must be `Axis1D`; `IA_Orbit`/`IA_Pan` must be `Axis2D`) and logs a warning/returns on mismatch.

### `ISelectableInterface`

| Function | Signature | Dispatch status |
|---|---|---|
| `OnSelected` | `UFUNCTION(BlueprintNativeEvent, BlueprintCallable) void OnSelected()` | Called by `ASimulationCameraController::HandleInteractionClick` on clicked actor |
| `OnHovered` | `UFUNCTION(BlueprintNativeEvent, BlueprintCallable) void OnHovered()` | Declared only; not called by plugin source |
| `OnDeselected` | `UFUNCTION(BlueprintNativeEvent, BlueprintCallable) void OnDeselected()` | Declared only; not called by plugin source |

Each has a default no-op `*_Implementation()`; C++ actors override `OnSelected_Implementation()` (or the other `*_Implementation` functions), and Blueprint actors can implement the corresponding Blueprint event.

## Integration and Usage

### 1. Enable and link the plugin

- Ensure `SimulationCameraControl` is enabled in `ProjectForge.uproject` (already true) and `EnhancedInput` remains enabled (declared by the plugin descriptor; host `DefaultInput.ini` already uses `EnhancedInputComponent`).
- In any host module using plugin types, add `"BaseSimulationCameraControl"` to `PublicDependencyModuleNames` (or `PrivateDependencyModuleNames`). Example verified in the host `ProjectForge.Build.cs`:

```csharp
PublicDependencyModuleNames.AddRange(new string[]
{
    "Core",
    "CoreUObject",
    "Engine",
    "BaseSimulationCameraControl",
});
```

### 2. Use `ASimulationCameraController` as the player controller

ProjectForge does this in `AProjectForgeGameModeBase`:

```cpp
#include "ProjectForgeGameModeBase.h"
#include "SimulationCameraController.h"

AProjectForgeGameModeBase::AProjectForgeGameModeBase()
{
    PlayerControllerClass = ASimulationCameraController::StaticClass();
}
```

On possession the controller enables the cursor and `GameAndUI` input mode and registers the camera input mapping context. If you possess a pawn with a different controller class, camera input and `IA_Click` selection will not be set up.

### 3. Build the camera pawn

- Create a Blueprint subclass of `ABaseSimulationCameraControl` (or use it directly in a level).
- Add a **Camera Movement** component (`UCameraMovementComponent`) to get zoom/orbit/keyboard pan and the five movement actions.
- Optionally add a **Camera Drag Pan** component (`UCameraDragPanComponent`) for the middle-mouse drag modifier and drag action.
- Edge pan is already present by default as `CameraEdgePan` (`UCameraEdgePanComponent`); remove it or set `bEnableEdgePanX` / `bEnableEdgePanY` to `false` in class defaults to opt out.
- Keep at least one `UCameraInputComponent` on the pawn. `SetupCameraInput()` and `BindActionsToEnhancedInput()` return early when the pawn has no `UCameraInputComponent`, which also prevents `IA_Click` from being registered.
- Tune camera properties in the Details panel/class defaults (see [Defaults](#defaults)).
- Do not expect components added at runtime after `BeginPlay` to be auto-wired to the pawn's delegates; `BeginPlay` only binds components already present.

### 4. Customize input bindings (optional)

Default setup requires no Input Action or Input Mapping Context assets: the controller collects component specs and builds a transient context at possession.

To override bindings:

1. Create a `UCameraInputBindings` Data Asset (the editor module provides `UCameraInputBindingsFactory`, which creates the asset and calls `PopulateDefaultActions()`), or construct one in C++.
2. Edit its `Actions` (names must match the handler names the components expect) and key specs. `BuildContext` supports `Boolean`, `Axis1D`, `Axis2D`, and `Axis3D` value types; use `Axis` + `bNegate` for multi-axis routing.
3. Assign the asset to `ASimulationCameraController::InputBindingsOverride`.
4. Include **every** action you need in the asset. When `InputBindingsOverride` is non-null, the controller uses the asset's `Actions` instead of the generated `component specs + IA_Click`; if `IA_Click` is absent from the override, click selection will not be bound. Include drag actions (`IA_Drag_Modifier`, `IA_Drag_Pan`) if the drag component is present, and movement actions with matching value types if the movement component is present.
5. `InputMappingPriority` on the controller controls context priority; `MappingPriority` on the `UCameraInputBindings` asset is not read by the controller at this baseline.

Custom input components can subclass `UCameraInputComponent`, override `GetActionSpecs_Implementation()` and `HandleAction_Implementation()`, and will be discovered by name through the same controller binding loop. `BindActionsToEnhancedInput` iterates `ActiveContext->GetMappings()` (key mappings), not unique actions; an action mapped to multiple keys is passed to `BindActionValueLambda` once per mapping in source. Verify runtime behavior when customizing multi-key actions (see [Verification Notes](#verification-notes)).

### 5. Implement selectable actors

Actors opt into click selection by implementing `ISelectableInterface` and handling `OnSelected_Implementation` (C++) or the `OnSelected` Blueprint event:

```cpp
// MySelectableActor.h
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "ISelectableInterface.h"
#include "MySelectableActor.generated.h"

UCLASS()
class MYGAME_API AMySelectableActor : public AActor, public ISelectableInterface
{
    GENERATED_BODY()

public:
    virtual void OnSelected_Implementation() override;
};
```

```cpp
// MySelectableActor.cpp
#include "MySelectableActor.h"

void AMySelectableActor::OnSelected_Implementation()
{
    // React to selection.
}
```

- The actor must be hit by the controller's cursor trace on `InteractionTraceChannel` (default `ECC_Visibility`). Collision responses on the actor's components must allow that trace channel to hit.
- If the cursor is over blocking UI, the plugin does not suppress the click; follow the host convention in `AWorkstation` / `AWeaponView` and check `UInputGuardSubsystem::IsPointerOverBlockingUI()` before reacting.
- The clicked actor's `OnSelected` is invoked directly; the plugin does not maintain a selection state. The host `UWeaponSelectionSubsystem` is a separate authority for weapon selection.

### 6. Host drag-pan contract

ProjectForge's `UWeaponDragSubsystem` treats the camera pawn as follows while dragging a weapon (verified in `Source/ProjectForgeInteraction/Private/WeaponDragSubsystem.cpp`):

```cpp
// Block drag-pan and stop any active drag-pan.
Pawn->Tags.AddUnique(FName(TEXT("BlockCameraDragPan")));
if (ABaseSimulationCameraControl* CameraPawn = Cast<ABaseSimulationCameraControl>(Pawn))
{
    CameraPawn->SetDragPanActive(false);
}

// Disable edge pan while dragging, saving the previous values.
if (UCameraEdgePanComponent* EdgePan = Pawn->FindComponentByClass<UCameraEdgePanComponent>())
{
    bSavedEdgePanX = EdgePan->bEnableEdgePanX;
    bSavedEdgePanY = EdgePan->bEnableEdgePanY;
    EdgePan->bEnableEdgePanX = false;
    EdgePan->bEnableEdgePanY = false;
}
```

On `EndDrag`, it removes the tag, calls `SetDragPanActive(false)` again, and restores the saved `bEnableEdgePanX`/`bEnableEdgePanY`. The `BlockCameraDragPan` actor tag is a plugin-level contract: `SetDragPanActive(true)` refuses to start and `UpdateDragPan` cancels/refuses panning while the tag is present. The edge-pan flags are `EditDefaultsOnly, BlueprintReadOnly` but can be changed from C++ as shown.

## Defaults

All values below are C++ defaults in the plugin source at commit `9df7a9e`, which is also the commit recorded by the host gitlink. Blueprint class defaults and placed actor instances in host Content can override the `EditAnywhere` values; those assets were not inspected for this document.

### Camera pawn (`ABaseSimulationCameraControl`)

| Property | Default | Edit mode / notes |
|---|---:|---|
| `MinArmLength` | `400.0f` | `EditAnywhere`, clamp min `10.0` |
| `MaxArmLength` | `2500.0f` | `EditAnywhere`, clamp min `100.0` |
| `ZoomStep` | `120.0f` | `EditAnywhere`, clamp min `1.0` |
| `bInvertZoom` | `false` | `EditAnywhere` |
| `OrbitYawSpeed` | `120.0f` | `EditAnywhere`, clamp min `0.0` |
| `OrbitPitchSpeed` | `90.0f` | `EditAnywhere`, clamp min `0.0` |
| `MinPitch` | `-75.0f` | `EditAnywhere`, clamp max `0.0`; swapped with `MaxPitch` in `BeginPlay` if inverted |
| `MaxPitch` | `-30.0f` | `EditAnywhere`, clamp max `0.0` |
| `PanSpeed` | `1500.0f` | `EditAnywhere`, clamp min `0.0`, cm/s |
| `RayLength` | `50000.0f` | `EditAnywhere`, clamp min `100.0`; bounds fallback plane intersection only |
| `GroundZ` | `0.0f` | `EditAnywhere`; fallback focus plane height |
| `JumpThreshold` | `100.0f` | `EditAnywhere`, clamp min `0.0`; max distance to update cached focus |
| `bInputEnabled` | `true` | `EditAnywhere` |
| `bDebug` | `false` | `EditAnywhere`; enables `DrawDebug*` output in `ApplyZoom` and `GetCursorWorldPoint` (not in `Tick`) |
| `ZoomInterpSpeed` | `15.0f` | `EditAnywhere`, clamp min `0.1` |
| `OrbitInterpSpeed` | `15.0f` | `EditAnywhere`, clamp min `0.1` |
| `PanInterpSpeed` | `15.0f` | `EditAnywhere`, clamp min `0.1` |
| `bSmoothZoom` | `true` | `EditAnywhere` |
| `bSmoothOrbit` | `true` | `EditAnywhere` |
| `bSmoothPan` | `true` | `EditAnywhere` |
| `bEnableGroundClamp` | `true` | `EditDefaultsOnly, BlueprintReadOnly` |
| `MinAltitudeAboveGround` | `50.0f` | `EditDefaultsOnly, BlueprintReadOnly`, clamp min `0.0`, cm |
| `GroundTraceUpOffset` | `200.0f` | `EditDefaultsOnly, BlueprintReadOnly`, clamp min `0.0`, cm |
| `GroundTraceDownDistance` | `5000.0f` | `EditDefaultsOnly, BlueprintReadOnly`, clamp min `100.0`, cm |
| `GroundTraceChannel` | `ECC_WorldStatic` | `EditDefaultsOnly, BlueprintReadOnly` |

Rig defaults from the constructor: `SpringArm->TargetArmLength = 1200.0f`, relative rotation `(-60, 0, 0)`, `bDoCollisionTest = false`, `bEnableCameraLag = false`; `Camera->bUsePawnControlRotation = false`; `AutoPossessPlayer = Player0`. The initial arm length is clamped to `[MinArmLength, MaxArmLength]` in `BeginPlay`.

### Components and controller

| Property | Default | Notes |
|---|---:|---|
| `UCameraInputComponent::bInputEnabled` | `true` | `EditAnywhere, BlueprintReadWrite`; read when collecting specs and choosing handlers in `SetupCameraInput`/`BindActionsToEnhancedInput` |
| `UCameraDragPanComponent::PanSpeedMultiplier` | `1.0f` | `EditAnywhere`, clamp min `0.0` |
| `UCameraDragPanComponent::InvertAxis` | `(-1, -1)` | `EditAnywhere`; scales `IA_Drag_Pan` broadcast |
| `UCameraEdgePanComponent::EdgeThreshold` | `10.0f` | `EditDefaultsOnly, BlueprintReadOnly`, clamp min `0.0`, pixels; `<= 0` disables tick effect |
| `UCameraEdgePanComponent::EdgePanSpeed` | `1.0f` | `EditDefaultsOnly, BlueprintReadOnly`, clamp min `0.0`; multiplier on pan axis |
| `UCameraEdgePanComponent::bEnableEdgePanX` | `true` | `EditDefaultsOnly, BlueprintReadOnly` |
| `UCameraEdgePanComponent::bEnableEdgePanY` | `true` | `EditDefaultsOnly, BlueprintReadOnly` |
| `ASimulationCameraController::InteractionTraceChannel` | `ECC_Visibility` | `EditDefaultsOnly, BlueprintReadOnly` |
| `ASimulationCameraController::InputBindingsOverride` | `nullptr` | `EditAnywhere, BlueprintReadWrite` |
| `ASimulationCameraController::InputMappingPriority` | `0` | `EditAnywhere, BlueprintReadWrite`, clamp min `0` |
| `UCameraInputBindings::MappingPriority` | `0` | `EditAnywhere, BlueprintReadWrite`; not used by controller currently |

## Authority and Configuration

- **Camera policy and authoritative numbers:** `GDD/01-bibles/camera.md` (status `PROPOSED`, version 0.1) declares that it owns camera numbers and policy, that `SimulationCameraControl` is only an implementation, and that if the plugin and the document disagree the document is correct and the plugin must be fixed. The document's invariant CAM-012 states that all camera numbers should live in the document and the plugin should not own binding gameplay defaults.
- **Current source state does not claim full compliance with that GDD.** As verified in source, the plugin exposes its own C++ defaults and does not read the GDD or any camera-policy config. Notable differences between the proposed GDD invariants and current plugin defaults/behavior:
  - CAM-002 / CAM-003 propose a fixed gameplay pitch (initial `-45°`) and 4-way 90° yaw snapping; the plugin supports free yaw and a pitch range (`MinPitch = -75°`, `MaxPitch = -30°`, initial rig pitch `-60°`).
  - CAM-004 proposes gameplay zoom clamp `600–2000 cm`; plugin defaults are `MinArmLength = 400`, `MaxArmLength = 2500`.
  - CAM-001 proposes fixed `30°` FOV and no FOV change on zoom; the plugin never writes `UCameraComponent::FieldOfView` (whether a Blueprint/level asset sets `30°` is outside plugin source and was not inspected).
  - CAM-005 says ground clamp is always active; the plugin implements a ground clamp enabled by default (`bEnableGroundClamp = true`) but allows disabling it and only clamps the pawn's Z against a trace under the pawn.
  - CAM-006 (occluder dither) is not implemented in plugin source.
  - CAM-007 (zoom under cursor, pan does not change pitch/yaw) is implemented.
- **Where values live for maintenance:**
  - Policy/calibration numbers: `GDD/01-bibles/camera.md` (human-owned, currently `PROPOSED`; calibration notes in `GDD/04-process/prototype-plan.md` reference CAM-002/CAM-003).
  - Implementation defaults: the C++ properties and constructors listed in [Defaults](#defaults).
  - Per-BP/level overrides: Blueprint subclasses of `ABaseSimulationCameraControl`, component defaults, controller `InputBindingsOverride` assets, and placed instances in `Content` (not inspected here).
  - Input action/key defaults come from four producer locations in the plugin source (unless overridden by `InputBindingsOverride`):
    1. `CameraInputDefaults::GetDefaultActionSpecs()` (`CameraInputDefaults.cpp`) defines the five movement specs; `UCameraMovementComponent::GetActionSpecs_Implementation()` returns this list directly (`CameraMovementComponent.cpp:5-8`).
    2. `UCameraInputBindings::PopulateDefaultActions()` (`CameraInputBindings.cpp`) defines the same five movement specs for a `UCameraInputBindings` asset (also used by the editor factory).
    3. `UCameraDragPanComponent::GetActionSpecs_Implementation()` hardcodes the drag actions `IA_Drag_Modifier` and `IA_Drag_Pan` (`CameraDragPanComponent.cpp:8-18`).
    4. `ASimulationCameraController::SetupCameraInput()` appends the controller-owned `IA_Click` spec (`SimulationCameraController.cpp:79-85`).
  - `CameraInputDefaults::MakeDefaultContext()` (`CameraInputDefaults.cpp:51-64`) is a public utility that builds a transient `UInputMappingContext` from `GetDefaultActionSpecs()`, but it currently has no call site in the plugin.

## Invariants, Limitations, and Unhandled Cases

### Current invariants

- The camera rig is a `SceneRoot` → `SpringArm` → `Camera` chain; pawn movement is horizontal (Z preserved in `Pan`, zoom anchor, and smoothing), while terrain clamp may adjust Z.
- Pitch target and rendered value are clamped to `[MinPitch, MaxPitch]` (after `BeginPlay` swaps inverted bounds); roll is always zeroed in `Tick`.
- Zoom target arm length stays within `[MinArmLength, MaxArmLength]`.
- Input-driven movement paths (`Pan`, `ApplyZoom`, `UpdateDragPan`) and focus intersection checks guard against non-finite vectors, logging and aborting the invalid update.
- Default input actions are matched by exact `FName` convention: `IA_Zoom`, `IA_Orbit`, `IA_Orbit_Modifier`, `IA_Pan`, `IA_Pan_Modifier`, `IA_Drag_Modifier`, `IA_Drag_Pan`, `IA_Click`.
- `BlockCameraDragPan` actor tag blocks cursor drag pan at both start and tick.
- `ASimulationCameraController` removes its previous mapping context before re-registering in `SetupCameraInput`; `ClearCameraInput` removes the active context.

### Known limitations / source-level observations

- **`OnHovered` / `OnDeselected` are not dispatched.** They exist on `ISelectableInterface` with implementation comments describing hover tracking, but the plugin source contains no call sites. This also conflicts with the statement in `GDD/04-process/prototype-plan.md` that the controller calls `OnSelected`/`OnHovered`/`OnDeselected`.
- **No UI guard in the plugin.** `HandleInteractionClick` does not consult `UInputGuardSubsystem`; host actors currently check it inside `OnSelected_Implementation`.
- **Selection requires at least one `UCameraInputComponent` on the pawn.** Without one, `SetupCameraInput` returns before appending `IA_Click`, and `BindActionsToEnhancedInput` also returns early. Add `UCameraMovementComponent` (or another `UCameraInputComponent`) even if only click selection is desired.
- **`InputBindingsOverride` replaces generated specs entirely.** The appended `IA_Click` exists only in the generated list; an override asset must include `IA_Click` and all required component actions.
- **`UCameraInputBindings::MappingPriority` is unused by the controller.** Priority comes from `ASimulationCameraController::InputMappingPriority`.
- **`SetInputEnabled` scope.** It only sets pawn `bInputEnabled`, which gates `Zoom`/`Orbit`/`Pan`; it does not unregister the mapping context, stop selection clicks, or stop drag pan. Component `bInputEnabled` is read during setup/binding; re-call `SetupCameraInput()` after changing it at runtime if a rebuild is needed.
- **`IA_Drag_Pan` / `OnDragPanInput` path is not wired to the pawn.** Drag panning in `ABaseSimulationCameraControl` is driven by `IA_Drag_Modifier` (default middle mouse at `9df7a9e`) and cursor-space anchor math in `Tick`; `UCameraDragPanComponent::OnDragPanInput` is broadcast but has no default subscriber. With both movement and drag components, the same button is the default key for both `IA_Pan_Modifier` and `IA_Drag_Modifier` (`MiddleMouseButton`).
- **Drag-pan anchor behavior.** `UpdateDragPan` computes `Delta = DragAnchorWorld - CursorWorld` and adds it to the current actor location every tick while the modifier is held; `DragAnchorWorld` is only set on the initial press in `SetDragPanActive`. This is observable from source; verify whether the intended cursor-anchored drag tracks correctly at runtime before relying on it.
- **Multi-key action binding.** `BindActionsToEnhancedInput` loops over `ActiveContext->GetMappings()` (one entry per key mapping) and binds `HandleAction` for every matching mapping; `IA_Pan` has four default key mappings. Runtime behavior of multiple bindings for one action was not executed/verified here.
- **Single-shot input setup assumptions.** Component discovery uses `GetComponents` in `SetupCameraInput` and `BindActionsToEnhancedInput`, and `BeginPlay` wires delegates once; components added later need explicit binding/re-setup.
- **Camera clamp scope.** `ApplyTerrainClamp` traces from the pawn and clamps the pawn's Z only; it is not a camera/spring-arm sweep and does not guarantee camera clearance around hills or ceilings. The spring arm has collision testing disabled.
- **GDD features not implemented in plugin source:** occlusion dithering (CAM-006), a plugin-enforced fixed FOV policy (CAM-001 is not written by the plugin; asset-level FOV was not inspected), yaw snapping (CAM-003), and readability metric enforcement (CAM-009). CAM-008 (no auto-rotate/follow-preview in build mode): the plugin source adds no auto-rotation or preview-follow behavior, though host bindings could add it. CAM-010 prohibits camera shake or cinematic camera movement during gameplay unless an event declares it; the plugin source adds no camera shake or cinematic movement, so its absence is compliance, not a missing feature. CAM-011: terrain clamping is applied after smoothing, but the spring arm has `bDoCollisionTest = false` and there is no camera/spring-arm sweep through geometry.
- **Debug category:** `LogSimulationCameraControl` is declared in a private internal header (`BaseSimulationCameraControl_Internal.h`) with verbose logs in movement/input paths.

## Verification Notes

- **Baseline inspected:** submodule HEAD and the host gitlink both point to `9df7a9e` (`9df7a9e250ab4500f00a62317aad01bcd438df22`). All plugin headers, `.cpp` files, `SimulationCameraControl.uplugin`, and both `.Build.cs` files were read statically at that checkout. Host integration references were checked in `ProjectForge.uproject`, `.gitmodules:1-8`, `Config/DefaultInput.ini:86-87`, `Source/ProjectForge/ProjectForgeGameModeBase.cpp`, the `ProjectForge` / `ProjectForgeInteraction` / `ProjectForgePresentation` `Build.cs` files, `Source/ProjectForgeInteraction/Private/WeaponDragSubsystem.cpp`, `Source/ProjectForgeInteraction/Public/Workstation.h`, `Source/ProjectForgeInteraction/Private/Workstation.cpp:132-146`, `Source/ProjectForgeInteraction/Private/WeaponSelectionSubsystem.cpp`, `Source/ProjectForgePresentation/Public/WeaponView.h`, `Source/ProjectForgePresentation/Private/WeaponView.cpp:352-407` (`NotifyActorBeginCursorOver`, `NotifyActorEndCursorOver`, and `OnSelected_Implementation`), and `GDD/01-bibles/camera.md` / `GDD/04-process/prototype-plan.md`.
- **Method:** static source inspection only. No build, compile, editor run, PIE session, or automated test was executed. No binary Blueprint/level/assets were opened; per-asset overrides of defaults could exist in `Content`.
- **Not proven without runtime/compile:**
  - Enhanced Input runtime dispatch behavior with multiple bindings per action and key-mapping modifiers;
  - actual cursor/edge-pan/drag-pan feel and drag anchor tracking in play;
  - terrain trace behavior on level collision geometry and whether clamp coordinates match the intended camera clearance;
  - any Blueprint/asset configuration in ProjectForge that overrides C++ defaults or assigns `InputBindingsOverride`;
  - GDD calibration outcomes (the Camera Bible is marked `PROPOSED` and its numbers are not necessarily final).

## Development

The plugin is a git submodule of the ProjectForge repository at `Plugins/SimulationCameraControl` (upstream `https://github.com/tsfarizi/SimulationCameraControl`). It has no standalone `.uproject` or `Target.cs` of its own; build and run through the ProjectForge targets from the repository root. When changing plugin code, rebuild the host project/targets and verify plugin behavior in ProjectForge, then update this README if public API, defaults, or input conventions change. Note that the plugin currently has no plugin-local unit-test target or tests in the repository.
