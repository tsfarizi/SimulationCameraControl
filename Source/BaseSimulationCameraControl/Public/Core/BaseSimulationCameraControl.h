#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Pawn.h"
#include "BaseSimulationCameraControl.generated.h"

class UCameraComponent;
class USpringArmComponent;
class USceneComponent;
class UEnhancedInputComponent;
class UCameraEdgePanComponent;

UCLASS(Blueprintable)
class BASESIMULATIONCAMERACONTROL_API ABaseSimulationCameraControl : public APawn
{
	GENERATED_BODY()

public:
	ABaseSimulationCameraControl();

	virtual void BeginPlay() override;
	virtual void Tick(float DeltaTime) override;
	virtual void SetupPlayerInputComponent(class UInputComponent* PlayerInputComponent) override;

	UFUNCTION(BlueprintCallable, Category = "Camera|Control")
	void SetInputEnabled(bool bInEnabled);

	UFUNCTION()
	void SetDragPanActive(bool bActive);

	UFUNCTION(BlueprintCallable, Category = "Camera|Control")
	void Zoom(float AxisValue);

	UFUNCTION(BlueprintCallable, Category = "Camera|Control")
	void Orbit(FVector2D AxisValue);

	UFUNCTION(BlueprintCallable, Category = "Camera|Control")
	void Pan(FVector2D AxisValue);

protected:
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Camera", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<USceneComponent> SceneRoot;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Camera", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<USpringArmComponent> SpringArm;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Camera", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UCameraComponent> Camera;

	/**
	 * Edge-pan component created automatically in the constructor. Drives
	 * pan input when the cursor hovers within EdgeThreshold pixels of any
	 * viewport edge. Active by default; opt out per-axis via
	 * bEnableEdgePanX/bEnableEdgePanY on the component, or remove the
	 * component entirely in the BP editor if edge panning is not wanted.
	 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Camera", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UCameraEdgePanComponent> EdgePanComponent;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Camera|Zoom", meta = (ClampMin = "10.0"))
	float MinArmLength = 400.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Camera|Zoom", meta = (ClampMin = "100.0"))
	float MaxArmLength = 2500.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Camera|Zoom", meta = (ClampMin = "1.0"))
	float ZoomStep = 120.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Camera|Zoom")
	bool bInvertZoom = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Camera|Orbit", meta = (ClampMin = "0.0"))
	float OrbitYawSpeed = 120.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Camera|Orbit", meta = (ClampMin = "0.0"))
	float OrbitPitchSpeed = 90.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Camera|Orbit", meta = (ClampMax = "0.0"))
	float MinPitch = -75.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Camera|Orbit", meta = (ClampMax = "0.0"))
	float MaxPitch = -30.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Camera|Pan", meta = (ClampMin = "0.0"))
	float PanSpeed = 1500.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Camera|Focus", meta = (ClampMin = "100.0"))
	float RayLength = 50000.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Camera|Focus")
	float GroundZ = 0.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Camera|Focus", meta = (ClampMin = "0.0"))
	float JumpThreshold = 100.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Camera|Input")
	bool bInputEnabled = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Camera|Debug")
	bool bDebug = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Camera|Smoothing", meta = (ClampMin = "0.1"))
	float ZoomInterpSpeed = 15.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Camera|Smoothing", meta = (ClampMin = "0.1"))
	float OrbitInterpSpeed = 15.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Camera|Smoothing", meta = (ClampMin = "0.1"))
	float PanInterpSpeed = 15.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Camera|Smoothing")
	bool bSmoothZoom = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Camera|Smoothing")
	bool bSmoothOrbit = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Camera|Smoothing")
	bool bSmoothPan = true;

	/** Master toggle for the terrain clamp that prevents the camera from clipping into hills. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Camera Control")
	bool bEnableGroundClamp = true;

	/** How far above the hit surface the camera pawn is forced to stay (cm). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Camera Control", meta = (ClampMin = "0.0"))
	float MinAltitudeAboveGround = 50.0f;

	/** Length of the upward portion of the terrain line trace, starting from the pawn (cm). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Camera Control", meta = (ClampMin = "0.0"))
	float GroundTraceUpOffset = 200.0f;

	/** Length of the downward portion of the terrain line trace (cm). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Camera Control", meta = (ClampMin = "100.0"))
	float GroundTraceDownDistance = 5000.0f;

	/** Collision channel used for the terrain line trace. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Camera Control")
	TEnumAsByte<ECollisionChannel> GroundTraceChannel = ECC_WorldStatic;

private:
	bool GetCursorWorldPoint(FVector& OutPoint);
	FVector GetStableFocusPoint();
	void ApplyZoom(float DesiredArmLength, const FVector& FocusPoint);
	void ApplyTerrainClamp();
	bool UpdateDragPan();

	FVector LastValidHitLocation = FVector::ZeroVector;
	bool bHasCachedFocus = false;

	bool bIsDragPanning = false;
	FVector DragAnchorWorld = FVector::ZeroVector;

	float TargetArmLength = 400.0f;
	FRotator TargetRelativeRotation = FRotator(-60.0f, 0.0f, 0.0f);
	FVector TargetActorLocation = FVector::ZeroVector;
	bool bTargetsInitialized = false;
	/** True while a zoom step's arm-length and anchor translation are still converging. */
	bool bZoomTweenActive = false;
};