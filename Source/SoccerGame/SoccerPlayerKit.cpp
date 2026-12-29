#include "SoccerPlayerKit.h"
#include "SoccerCharacter.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/SceneComponent.h"
#include "Engine/Texture2D.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"

namespace
{
	struct FKitAssets
	{
		UMaterialInterface* CatShirt = nullptr;
		UMaterialInterface* DuckShirt = nullptr;
		UMaterialInterface* KeeperShirt = nullptr;
		UMaterialInterface* Shorts = nullptr;
		UMaterialInterface* Socks = nullptr;
		UTexture2D* CrestCat = nullptr;
		UTexture2D* CrestDuck = nullptr;
	};

	FKitAssets& Kits()
	{
		static FKitAssets Loaded;
		static bool bInit = false;
		if (!bInit)
		{
			bInit = true;
			auto LoadMat = [](const TCHAR* Path) -> UMaterialInterface*
			{
				return LoadObject<UMaterialInterface>(nullptr, Path);
			};
			auto LoadTex = [](const TCHAR* Path) -> UTexture2D*
			{
				return LoadObject<UTexture2D>(nullptr, Path);
			};
			Loaded.CatShirt = LoadMat(TEXT("/Game/Characters/Kits/MI_Cat_Field_Shirt.MI_Cat_Field_Shirt"));
			Loaded.DuckShirt = LoadMat(TEXT("/Game/Characters/Kits/MI_Duck_Field_Shirt.MI_Duck_Field_Shirt"));
			Loaded.KeeperShirt = LoadMat(TEXT("/Game/Characters/Kits/MI_Kit_Keeper_Shirt.MI_Kit_Keeper_Shirt"));
			Loaded.Shorts = LoadMat(TEXT("/Game/Characters/Kits/MI_Kit_Shorts.MI_Kit_Shorts"));
			Loaded.Socks = LoadMat(TEXT("/Game/Characters/Kits/MI_Kit_Socks.MI_Kit_Socks"));
			Loaded.CrestCat = LoadTex(TEXT("/Game/UI/T_Crest_Cat.T_Crest_Cat"));
			Loaded.CrestDuck = LoadTex(TEXT("/Game/UI/T_Crest_Duck.T_Crest_Duck"));
		}
		return Loaded;
	}

	UTexture2D* LoadNumberTexture(int32 ShirtNumber)
	{
		if (ShirtNumber < 1 || ShirtNumber > 99)
		{
			return nullptr;
		}
		const FString Path = FString::Printf(TEXT("/Game/Characters/Kits/Numbers/T_ShirtNumber_%02d.T_ShirtNumber_%02d"), ShirtNumber, ShirtNumber);
		return LoadObject<UTexture2D>(nullptr, *Path);
	}

	FLinearColor FabricTintFor(ETeam Team, int32 ShirtNumber)
	{
		// Small per-player variation so teammates are not identical at midfield distance.
		const uint32 Hash = uint32(ShirtNumber) * 31u + (Team == ETeam::Cat ? 11u : 23u);
		const float Jitter = (static_cast<float>(Hash % 17u) - 8.f) * 0.012f;
		return FLinearColor(1.f + Jitter, 1.f - Jitter * 0.5f, 1.f + Jitter * 0.25f, 1.f);
	}

	UMaterialInstanceDynamic* ApplySlotMaterial(USkeletalMeshComponent* Skel, int32 Slot, UMaterialInterface* Parent,
		const FLinearColor& FabricTint, UTexture2D* Number, UTexture2D* Crest)
	{
		UMaterialInstanceDynamic* MID = Skel->CreateDynamicMaterialInstance(Slot, Parent);
		if (!MID)
		{
			return nullptr;
		}
		MID->SetVectorParameterValue(TEXT("FabricTint"), FabricTint);
		if (Number)
		{
			MID->SetTextureParameterValue(TEXT("NumberTexture"), Number);
		}
		if (Crest)
		{
			MID->SetTextureParameterValue(TEXT("CrestTexture"), Crest);
		}
		return MID;
	}

	void ApplyMaterialsToCloth(USkeletalMeshComponent* Skel, UMaterialInterface* Shirt, UMaterialInterface* Shorts,
		UMaterialInterface* Socks, UTexture2D* Number, UTexture2D* Crest, const FLinearColor& FabricTint)
	{
		if (!Skel || !Shirt)
		{
			return;
		}
		const int32 NumSlots = Skel->GetNumMaterials();
		for (int32 Slot = 0; Slot < NumSlots; ++Slot)
		{
			UMaterialInterface* Parent = Shirt;
			bool bShirtSlot = Slot == 0;
			if (Slot == 1 && Shorts)
			{
				Parent = Shorts;
				bShirtSlot = false;
			}
			else if (Slot >= 2 && Socks)
			{
				Parent = Socks;
				bShirtSlot = false;
			}
			ApplySlotMaterial(Skel, Slot, Parent, FabricTint, bShirtSlot ? Number : nullptr, bShirtSlot ? Crest : nullptr);
		}
	}

	void HideChefHat(ASoccerCharacter* Character)
	{
		TArray<USceneComponent*> Parts;
		Character->GetComponents(Parts);
		for (USceneComponent* Part : Parts)
		{
			if (Part->GetFName() == TEXT("Cat_Cap"))
			{
				Part->SetVisibility(false);
				Part->SetHiddenInGame(true);
			}
		}
	}

	USkeletalMeshComponent* FindSkel(ASoccerCharacter* Character, FName Name)
	{
		TArray<USkeletalMeshComponent*> Skels;
		Character->GetComponents(Skels);
		for (USkeletalMeshComponent* Skel : Skels)
		{
			if (Skel->GetFName() == Name)
			{
				return Skel;
			}
		}
		return nullptr;
	}
}

int32 SoccerPlayerKit::ShirtNumberForSlot(int32 SlotIndex)
{
	static const int32 Numbers[] = { 1, 2, 3, 9, 10 };
	return SlotIndex >= 0 && SlotIndex < UE_ARRAY_COUNT(Numbers) ? Numbers[SlotIndex] : SlotIndex + 1;
}

FString SoccerPlayerKit::ShirtNameFor(ETeam Team, int32 ShirtNumber)
{
	static const TCHAR* Cat[] = { TEXT("Mittens"), TEXT("Whiskers"), TEXT("Pounce"), TEXT("Stripe"), TEXT("Turk") };
	static const TCHAR* Duck[] = { TEXT("Quackers"), TEXT("Paddy"), TEXT("Dublin"), TEXT("Waddle"), TEXT("Sham") };
	const TCHAR* const* Roster = Team == ETeam::Cat ? Cat : Duck;
	for (int32 i = 0; i < UE_ARRAY_COUNT(Cat); ++i)
	{
		if (ShirtNumberForSlot(i) == ShirtNumber)
		{
			return Roster[i];
		}
	}
	return FString();
}

void SoccerPlayerKit::ApplyMatchKit(ASoccerCharacter* Character)
{
	if (!Character || Character->bIsReferee)
	{
		return;
	}
	const int32 Number = Character->ShirtNumber > 0 ? Character->ShirtNumber : 1;
	const FKitAssets& Assets = Kits();
	UMaterialInterface* Shirt = Character->FormationRole == EFormationRole::Keeper ? Assets.KeeperShirt : nullptr;
	if (!Shirt)
	{
		Shirt = Character->Team == ETeam::Cat ? Assets.CatShirt : Assets.DuckShirt;
	}
	if (!Shirt)
	{
		return;
	}
	UTexture2D* const NumberTex = LoadNumberTexture(Number);
	UTexture2D* const Crest = Character->Team == ETeam::Cat ? Assets.CrestCat : Assets.CrestDuck;
	const FLinearColor Tint = FabricTintFor(Character->Team, Number);

	if (Character->Team == ETeam::Cat)
	{
		HideChefHat(Character);
		if (USkeletalMeshComponent* Cloth = FindSkel(Character, TEXT("Cat_Cloths_Body_Bind")))
		{
			ApplyMaterialsToCloth(Cloth, Shirt, Assets.Shorts, Assets.Socks, NumberTex, Crest, Tint);
		}
	}
	else
	{
		for (FName Name : { TEXT("Cloths"), TEXT("Cloths_Head") })
		{
			if (USkeletalMeshComponent* Cloth = FindSkel(Character, Name))
			{
				ApplyMaterialsToCloth(Cloth, Shirt, Assets.Shorts, Assets.Socks, NumberTex, Crest, Tint);
			}
		}
	}
}