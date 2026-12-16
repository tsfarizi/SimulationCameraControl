#include "BaseSimulationCameraControl.h"
#include "BaseSimulationCameraControl_Internal.h"
#include "GameFramework/SpringArmComponent.h"
#include "Camera/CameraComponent.h"
#include "Engine/World.h"
#include "DrawDebugHelpers.h"

using SimulationCameraControl::Private::IsVectorFinite;
using SimulationCameraControl::Private::KINDA_SMALL_NUMBER_CM;

void ABaseSimulationCameraControl::Zoom(float AxisValue)
{
	const float CurrentArm = SpringArm ? SpringArm->TargetArmLength : -1.0f;
	UE_LOG(LogSimulationCameraControl, Verbose, TEXT("Zoom: Axis=%.3f Arm=%.2f TargetArm=%.2f Input=%s"),
		AxisValue, CurrentArm, TargetArmLength, bInputEnabled ? TEXT("true") : TEXT("false"));

	if (!bInputEnabled || !SpringArm || FMath::IsNearlyZero(AxisValue, KINDA_SMALL_NUMBER_CM))
	{
		if (!SpringArm)
		{
			UE_LOG(LogSimulationCameraControl, Warning, TEXT("Zoom aborted: SpringArm not available."));
		}
		return;
	}

	const float Direction = bInvertZoom ? -AxisValue : AxisValue;
	// Accumulate from the pending target, not the smoothed arm length, so
	// multiple wheel notches during one interpolation still sum correctly.
	const float DesiredArmLength = FMath::Clamp(TargetArmLength - Direction * ZoomStep, MinArmLength, MaxArmLength);
	if (FMath::IsNearlyEqual(DesiredArmLength, TargetArmLength, KINDA_SMALL_NUMBER_CM))
	{
		return;
	}

	const FVector FocusPoint = GetStableFocusPoint();
	ApplyZoom(DesiredArmLength, FocusPoint);
}

void ABaseSimulationCameraControl::Orbit(FVector2D AxisValue)
{
	const FRotator CurrentRotation = SpringArm ? SpringArm->GetRelativeRotation() : FRotator::ZeroRotator;
	UE_LOG(LogSimulationCameraControl, Verbose, TEXT("Orbit: Axis=(%.3f, %.3f) Rot=%s Input=%s"),
		AxisValue.X, AxisValue.Y, *CurrentRotation.ToCompactString(), bInputEnabled ? TEXT("true") : TEXT("false"));

	if (!bInputEnabled || !SpringArm || AxisValue.IsNearlyZero())
	{
		if (!SpringArm)
		{
			UE_LOG(LogSimulationCameraControl, Warning, TEXT("Orbit aborted: SpringArm not available."));
		}
		return;
	}

	const float DeltaSeconds = GetWorld() ? GetWorld()->GetDeltaSeconds() : 0.0f;
	if (DeltaSeconds <= 0.0f)
	{
		return;
	}

	// Update target rotation for smooth interpolation in Tick
	FRotator NewRotation = TargetRelativeRotation;
	NewRotation.Yaw   += AxisValue.X * OrbitYawSpeed   * DeltaSeconds;
	NewRotation.Pitch  = FMath::Clamp(NewRotation.Pitch + AxisValue.Y * OrbitPitchSpeed * DeltaSeconds, MinPitch, MaxPitch);
	NewRotation.Roll   = 0.0f;

	TargetRelativeRotation = NewRotation;

	UE_LOG(LogSimulationCameraControl, Verbose, TEXT("Orbit result: TargetRot=%s Arm=%.2f"),
		*TargetRelativeRotation.ToCompactString(), TargetArmLength);
}

void ABaseSimulationCameraControl::SetDragPanActive(bool bActive)
{
	if (!bActive)
	{
		bIsDragPanning = false;
		return;
	}

	// Shared input gate: grid selection marks the pawn while a left-drag box
	// selection is active, so the same drag does not also pan the camera.
	if (ActorHasTag(FName(TEXT("BlockCameraDragPan"))))
	{
		bIsDragPanning = false;
		return;
	}

	// Boolean actions broadcast on every trigger while held; only the initial
	// press may capture the anchor, otherwise the anchor would follow the
	// cursor and no panning delta would ever accumulate.
	if (bIsDragPanning)
	{
		return;
	}

	FVector CursorWorld;
	if (GetCursorWorldPoint(CursorWorld))
	{
		DragAnchorWorld = CursorWorld;
		bIsDragPanning = true;
		return;
	}

	bIsDragPanning = false;
	UE_LOG(LogSimulationCameraControl, Verbose,
		TEXT("DragPan: cursor world point unavailable; drag not started."));
}

bool ABaseSimulationCameraControl::UpdateDragPan()
{
	if (ActorHasTag(FName(TEXT("BlockCameraDragPan"))))
	{
		bIsDragPanning = false;
		return true;
	}

	if (!bIsDragPanning)
	{
		return false;
	}

	FVector CursorWorld;
	if (!GetCursorWorldPoint(CursorWorld))
	{
		return true;
	}

	FVector Delta = DragAnchorWorld - CursorWorld;
	Delta.Z = 0.0f;
	if (Delta.IsNearlyZero())
	{
		return true;
	}

	const FVector NewLocation = GetActorLocation() + Delta;
	if (!IsVectorFinite(NewLocation))
	{
		UE_LOG(LogSimulationCameraControl, Warning, TEXT("DragPan aborted: non-finite location."));
		return true;
	}

	SetActorLocation(NewLocation);
	TargetActorLocation = NewLocation;
	LastValidHitLocation = DragAnchorWorld;
	bHasCachedFocus = true;
	return true;
}

void ABaseSimulationCameraControl::Pan(FVector2D AxisValue)
{
	if (bIsDragPanning)
	{
		return;
	}

	const FVector CurrentLocation = GetActorLocation();
	UE_LOG(LogSimulationCameraControl, Verbose, TEXT("Pan: Axis=(%.3f, %.3f) Loc=%s Input=%s"),
		AxisValue.X, AxisValue.Y, *CurrentLocation.ToCompactString(), bInputEnabled ? TEXT("true") : TEXT("false"));

	if (!bInputEnabled || !SpringArm || AxisValue.IsNearlyZero())
	{
		if (!SpringArm)
		{
			UE_LOG(LogSimulationCameraControl, Warning, TEXT("Pan aborted: SpringArm not available."));
		}
		return;
	}

	const float DeltaSeconds = GetWorld() ? GetWorld()->GetDeltaSeconds() : 0.0f;
	if (DeltaSeconds <= 0.0f)
	{
		return;
	}

	FVector Forward = SpringArm->GetForwardVector();
	Forward.Z = 0.0f;
	if (!Forward.Normalize())
	{
		Forward = FVector::ForwardVector;
	}

	FVector Right = FVector::CrossProduct(FVector::UpVector, Forward);
	if (!Right.Normalize())
	{
		Right = FVector::RightVector;
	}

	FVector Movement = (Forward * AxisValue.Y + Right * AxisValue.X) * PanSpeed * DeltaSeconds;
	Movement.Z = 0.0f;

	if (Movement.IsNearlyZero())
	{
		return;
	}

	// Accumulate on the target so pan input does not discard in-flight zoom
	// anchor translation (or pending smooth-pan interpolation).
	const FVector NewLocation = TargetActorLocation + Movement;
	if (!IsVectorFinite(NewLocation))
	{
		UE_LOG(LogSimulationCameraControl, Warning, TEXT("Pan aborted: computed non-finite location."));
		return;
	}

	// Update target location for smooth interpolation in Tick
	TargetActorLocation = NewLocation;

	if (bHasCachedFocus)
	{
		LastValidHitLocation += Movement;
	}

	FVector ImmediateFocus;
	if (GetCursorWorldPoint(ImmediateFocus))
	{
		LastValidHitLocation = ImmediateFocus;
		bHasCachedFocus = true;
	}

	UE_LOG(LogSimulationCameraControl, Verbose, TEXT("Pan result: Movement=%s TargetLoc=%s"),
		*Movement.ToCompactString(), *TargetActorLocation.ToCompactString());
}

void ABaseSimulationCameraControl::ApplyZoom(float DesiredArmLength, const FVector& FocusPoint)
{
	if (!SpringArm)
	{
		UE_LOG(LogSimulationCameraControl, Warning, TEXT("ApplyZoom aborted: SpringArm not available."));
		return;
	}
	if (!Camera)
	{
		UE_LOG(LogSimulationCameraControl, Warning, TEXT("ApplyZoom aborted: Camera not available."));
		return;
	}

	const FVector PawnLocation   = GetActorLocation();
	const FVector CameraLocation = Camera->GetComponentLocation();

	const float CurrentArm  = SpringArm->TargetArmLength;
	const float ClampedArm  = FMath::Clamp(DesiredArmLength, MinArmLength, MaxArmLength);
	const float ArmDelta    = ClampedArm - CurrentArm;

	UE_LOG(LogSimulationCameraControl, Verbose, TEXT("ApplyZoom: CurrentArm=%.2f Desired=%.2f Clamped=%.2f ArmDelta=%.2f Focus=%s Cam=%s Pawn=%s"),
		CurrentArm, DesiredArmLength, ClampedArm, ArmDelta,
		*FocusPoint.ToCompactString(), *CameraLocation.ToCompactString(), *PawnLocation.ToCompactString());

	if (FMath::IsNearlyZero(ArmDelta, KINDA_SMALL_NUMBER_CM))
	{
		// Reversing a step can land exactly on the currently displayed arm
		// length; cancel the previous anchor destination instead of leaving
		// a stale pan target behind.
		TargetArmLength = ClampedArm;
		TargetActorLocation = PawnLocation;
		bZoomTweenActive = false;
		return;
	}

	FVector RayDir = FocusPoint - CameraLocation;
	if (!RayDir.Normalize())
	{
		RayDir = SpringArm->GetForwardVector();
		if (!RayDir.Normalize())
		{
			UE_LOG(LogSimulationCameraControl, Warning, TEXT("ApplyZoom: unable to determine ray direction."));
			TargetArmLength = ClampedArm;
			return;
		}
	}

	const FVector NewCameraLocation = CameraLocation - RayDir * ArmDelta;
	const FVector ArmForward = SpringArm->GetForwardVector();
	FVector NewPawnLocation = NewCameraLocation + ArmForward * ClampedArm;
	NewPawnLocation.Z = PawnLocation.Z;

	if (!IsVectorFinite(NewPawnLocation))
	{
		UE_LOG(LogSimulationCameraControl, Warning, TEXT("ApplyZoom aborted: computed non-finite pawn location."));
		TargetArmLength = ClampedArm;
		return;
	}

	// Update target values for smooth interpolation in Tick
	TargetArmLength = ClampedArm;
	TargetActorLocation = NewPawnLocation;
	bZoomTweenActive = true;

	LastValidHitLocation = FocusPoint;
	bHasCachedFocus = true;

	UE_LOG(LogSimulationCameraControl, Verbose, TEXT("ApplyZoom result: TargetArm=%.2f TargetLoc=%s"),
		TargetArmLength, *TargetActorLocation.ToCompactString());

	if (bDebug && GetWorld())
	{
		DrawDebugLine(GetWorld(), CameraLocation, FocusPoint, FColor::Cyan, false, 0.05f, 0, 1.5f);
		DrawDebugLine(GetWorld(), NewCameraLocation, FocusPoint, FColor::Blue, false, 0.05f, 0, 1.5f);
	}
}
