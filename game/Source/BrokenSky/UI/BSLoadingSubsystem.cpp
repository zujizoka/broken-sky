// The loading screen: when it comes, what "ready" is, when it lifts. The picture itself is SBSLoadingScreen.cpp, the
// words it takes from the game's data are BSLoadingLines.cpp, its test commands BSLoadingCheats.cpp.

#include "BSLoadingSubsystem.h"
#include "AssetCompilingManager.h"
#include "BSCombatComponent.h"
#include "BSCombatSubsystem.h"
#include "BSHeroCharacter.h"
#include "BSLoadingCheats.h"
#include "BSSaveSubsystem.h"
#include "BSLoadingSettings.h"
#include "BSUISettings.h"
#include "BSUIStyle.h"
#include "BSUISubsystem.h"
#include "BrokenSky.h"
#include "BSText.h"
#include "BSTextSubsystem.h"
#include "Components/HierarchicalInstancedStaticMeshComponent.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/GameViewportClient.h"
#include "Engine/LevelStreaming.h"
#include "Engine/StreamableRenderAsset.h"
#include "Engine/Texture2D.h"
#include "EngineUtils.h"
#include "Framework/Application/IInputProcessor.h"
#include "Framework/Application/SlateApplication.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformTime.h"
#include "ImageUtils.h"
#include "LandscapeProxy.h"
#include "Misc/App.h"
#include "Misc/CommandLine.h"
#include "Misc/PackageName.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "MoviePlayer.h"
#include "SBSLoadingScreen.h"
#include "TextureResource.h"
#if WITH_EDITOR
#include "TextureCompiler.h"
#endif
#include "UObject/Package.h"
#include "UObject/UObjectIterator.h"
#include "UnrealClient.h"
#include "BSKeyMap.h"

/** The language the screen's lines were gathered in (BSLoadingLines.cpp). */
extern int32 GBSLoadingLinesLanguage;
extern int32 GBSLoadingLinesKeys;

/** While the screen is up nothing typed or clicked reaches what lies under it. A key let go is let through, so that no key stays held. */
class FBSLoadingInput : public IInputProcessor
{
public:
	virtual void Tick(const float DeltaTime, FSlateApplication& SlateApp, TSharedRef<ICursor> Cursor) override {}
	virtual bool HandleKeyDownEvent(FSlateApplication& SlateApp, const FKeyEvent& InKeyEvent) override { return true; }
	virtual bool HandleMouseButtonDownEvent(FSlateApplication& SlateApp, const FPointerEvent& MouseEvent) override { return true; }
	virtual bool HandleMouseButtonDoubleClickEvent(FSlateApplication& SlateApp, const FPointerEvent& MouseEvent) override { return true; }
	virtual bool HandleMouseWheelOrGestureEvent(FSlateApplication& SlateApp, const FPointerEvent& InWheelEvent, const FPointerEvent* InGestureEvent) override { return true; }
	virtual const TCHAR* GetDebugName() const override { return TEXT("BSLoadingInput"); }
};

FString FBSLoadingMeasure::Describe() const
{
	return FString::Printf(TEXT("the world has begun %s, the hero is there %s; being prepared by the engine %d; textures and meshes streaming %d; sub-levels on their way %d; grass %s; nobody new near the hero for %.1f s"),
		bWorld ? TEXT("yes") : TEXT("no"), bHero ? TEXT("yes") : TEXT("no"), Preparing, Streaming, Levels,
		bLand ? *FString::Printf(TEXT("%d patches, %d being built, unchanged for %.1f s (%d let go, not waited for)"), GrassPatches, GrassBuilding, GrassQuiet, GrassLetGo) : TEXT("no land that grows any"), SpawnQuiet);
}

float FBSLoadingMeasure::Share() const
{
	const int32 Ready = (bWorld ? 1 : 0) + (bHero ? 1 : 0) + (Preparing == 0 ? 1 : 0) + (Streaming == 0 ? 1 : 0) + (Levels == 0 ? 1 : 0) + (bGrass ? 1 : 0) + (bPeople ? 1 : 0);
	return static_cast<float>(Ready) / 7.f;
}

FString FBSLoadingMeasure::DescribeMissing() const
{
	TArray<FString> Parts;
	if (!bWorld)
	{
		Parts.Add(TEXT("the world has not begun"));
	}
	if (!bHero)
	{
		Parts.Add(TEXT("the player has no hero"));
	}
	if (Preparing > 0)
	{
		Parts.Add(FString::Printf(TEXT("the engine is still preparing %d shaders, textures or meshes"), Preparing));
	}
	if (Streaming > 0)
	{
		Parts.Add(FString::Printf(TEXT("%d textures or meshes are still streaming in"), Streaming));
	}
	if (Levels > 0)
	{
		Parts.Add(FString::Printf(TEXT("%d sub-levels are on their way"), Levels));
	}
	if (!bGrass)
	{
		Parts.Add(GrassPatches > 0 ? FString::Printf(TEXT("the grass is still growing (%d patches, %d being built, changed %.1f s ago)"), GrassPatches, GrassBuilding, GrassQuiet)
			: TEXT("the land has no grass yet"));
	}
	if (!bPeople)
	{
		Parts.Add(FString::Printf(TEXT("somebody appeared near the hero %.1f s ago"), SpawnQuiet));
	}
	return Parts.Num() > 0 ? FString::Join(Parts, TEXT("; ")) : TEXT("nothing");
}

UBSLoadingSubsystem* UBSLoadingSubsystem::Get(const UObject* WorldContext)
{
	const UWorld* World = WorldContext ? WorldContext->GetWorld() : nullptr;
	const UGameInstance* Instance = World ? World->GetGameInstance() : nullptr;
	return Instance ? Instance->GetSubsystem<UBSLoadingSubsystem>() : nullptr;
}

bool UBSLoadingSubsystem::CoverThen(const UObject* WorldContext, const FString& Reason, TFunction<void()> Action)
{
	UBSLoadingSubsystem* Loading = Get(WorldContext);
	if (!Loading || Loading->bRunningAction)
	{
		return false;
	}
	return Loading->Cover(Reason, UBSLoadingSettings::Get()->MaxWaitMoveSeconds, MoveTemp(Action));
}

bool UBSLoadingSubsystem::IsShowing(const UObject* WorldContext)
{
	const UBSLoadingSubsystem* Loading = Get(WorldContext);
	return Loading && Loading->Phase != EPhase::Idle;
}

bool UBSLoadingSubsystem::IsCovering(const UObject* WorldContext)
{
	const UBSLoadingSubsystem* Loading = Get(WorldContext);
	return Loading && (Loading->Phase == EPhase::Coming || Loading->Phase == EPhase::Up);
}

void UBSLoadingSubsystem::HoldWhile(TFunction<bool()> Waiting)
{
	if (Phase != EPhase::Idle && Phase != EPhase::Lifting && Waiting)
	{
		Holds.Add(MoveTemp(Waiting));
	}
}

bool UBSLoadingSubsystem::IsHeld() const
{
	for (const TFunction<bool()>& Waiting : Holds)
	{
		if (Waiting())
		{
			return true;
		}
	}
	return false;
}

void UBSLoadingSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	// The first screen asks whose hero is saved (PickLook) and gathers translated lines: both subsystems go before it.
	Collection.InitializeDependency<UBSSaveSubsystem>();
	Collection.InitializeDependency<UBSTextSubsystem>();
	const UBSLoadingSettings* Config = UBSLoadingSettings::Get();
	const TCHAR* CommandLine = FCommandLine::Get();
	// A person's game has the screen. An unattended run (every test: run_game.ps1 passes -unattended) and the editor's
	// own play have it only with -BSLoading, so that a test starts as fast as it did.
	const bool bPerson = !FApp::IsUnattended() && !GIsEditor;
	const bool bAsked = FParse::Param(CommandLine, TEXT("BSLoading"));
	const bool bCanDraw = FSlateApplication::IsInitialized() && !IsRunningDedicatedServer() && !IsRunningCommandlet();
	bEnabled = bCanDraw && !FParse::Param(CommandLine, TEXT("BSNoLoading")) && (bAsked || (Config->bEnabled && bPerson));
	// The engine's own lines over the picture ("Preparing Shaders (24)") are never part of the game.
	bMessagesOff = Config->bHideEngineMessages && !GIsEditor && !FParse::Param(CommandLine, TEXT("BSScreenMessages"));
	// A test's own teleports are not covered unless it asks (BSLoadingFarMoves 1).
	FString TestFile;
	bFarMoves = !FParse::Value(CommandLine, TEXT("BSTest="), TestFile);
	FParse::Value(CommandLine, TEXT("BSLoadingShots="), ShotPrefix);
	int32 Seed = 0;
	Random.Initialize(FParse::Value(CommandLine, TEXT("BSLoadingSeed="), Seed) ? Seed : static_cast<int32>(FPlatformTime::Cycles64() & 0x7fffffff));
	// The stills: every picture of the folder, by name, then the rows of the settings that the folder did not give.
	StillRows.Reset();
	int32 FromFolder = 0;
	if (!Config->StillsFolder.IsEmpty())
	{
		const FString Folder = FPaths::Combine(FPaths::ProjectContentDir(), Config->StillsFolder);
		TArray<FString> Found;
		for (const TCHAR* Pattern : { TEXT("*.jpg"), TEXT("*.jpeg"), TEXT("*.png") })
		{
			TArray<FString> Some;
			IFileManager::Get().FindFiles(Some, *FPaths::Combine(Folder, Pattern), true, false);
			Found.Append(Some);
		}
		Found.Sort();
		for (const FString& Name : Found)
		{
			StillRows.AddUnique(FPaths::Combine(Config->StillsFolder, Name).Replace(TEXT("\\"), TEXT("/")));
		}
		FromFolder = StillRows.Num();
	}
	for (const FString& Row : Config->Stills)
	{
		const FString Clean = Row.TrimStartAndEnd().Replace(TEXT("\\"), TEXT("/"));
		if (!Clean.IsEmpty() && !StillRows.ContainsByPredicate([&Clean](const FString& Has) { return Has.Equals(Clean, ESearchCase::IgnoreCase); }))
		{
			StillRows.Add(Clean);
		}
	}

	if (bCanDraw)
	{
		PreTickHandle = FSlateApplication::Get().OnPreTick().AddUObject(this, &UBSLoadingSubsystem::OnSlatePreTick);
	}
	PreLoadHandle = FCoreUObjectDelegates::PreLoadMap.AddUObject(this, &UBSLoadingSubsystem::OnPreLoadMap);
	PostLoadHandle = FCoreUObjectDelegates::PostLoadMapWithWorld.AddUObject(this, &UBSLoadingSubsystem::OnPostLoadMap);
	const bool bMovie = bCanDraw && IsMoviePlayerEnabled() && GetMoviePlayer();
	if (bMovie)
	{
		MovieHandle = GetMoviePlayer()->OnPrepareLoadingScreen().AddUObject(this, &UBSLoadingSubsystem::OnPrepareMovie);
	}
	UBSLoadingCheats::RegisterWithCheatManagers();
	if (bMessagesOff)
	{
		GAreScreenMessagesEnabled = false;
	}
	UE_LOG(LogBrokenSky, Display, TEXT("Loading: the loading screen is %s in this run (a person's game %d, -BSLoading %d, the settings %d); the engine's own on-screen lines are %s; while a level loads the engine's loading thread %s"),
		bEnabled ? TEXT("on") : TEXT("off"), bPerson ? 1 : 0, bAsked ? 1 : 0, Config->bEnabled ? 1 : 0,
		bMessagesOff ? TEXT("off") : TEXT("left as they are"), bMovie ? TEXT("can draw it") : TEXT("is not there (-NoLoadingScreen, or no picture)"));
	UE_LOG(LogBrokenSky, Display, TEXT("Loading: %d stills: %d from the folder Content/%s, %d more named in the settings; this is %.1f s after the game's process began"),
		StillRows.Num(), FromFolder, *Config->StillsFolder, StillRows.Num() - FromFolder, FPlatformTime::Seconds() - GStartTime);
	if (bEnabled)
	{
		Cover(TEXT("the game starts"), Config->MaxWaitStartSeconds, nullptr);
	}
}

void UBSLoadingSubsystem::Deinitialize()
{
	if (FSlateApplication::IsInitialized())
	{
		FSlateApplication::Get().OnPreTick().Remove(PreTickHandle);
		BlockInput(false);
	}
	FCoreUObjectDelegates::PreLoadMap.Remove(PreLoadHandle);
	FCoreUObjectDelegates::PostLoadMapWithWorld.Remove(PostLoadHandle);
	if (MovieHandle.IsValid() && GetMoviePlayer())
	{
		GetMoviePlayer()->OnPrepareLoadingScreen().Remove(MovieHandle);
	}
	if (UWorld* World = SpawnWorld.Get())
	{
		World->RemoveOnActorSpawnedHandler(SpawnHandle);
	}
	DetachWidget();
	Widget.Reset();
	Look.Reset();
	Super::Deinitialize();
}

// ---------------------------------------------------------------------------------------------- the look

void UBSLoadingSubsystem::MakeLook()
{
	if (Look.IsValid())
	{
		return;
	}
	const UBSLoadingSettings* Config = UBSLoadingSettings::Get();
	const UBSUISettings* Interface = UBSUISettings::Get();
	Look = MakeShared<FBSLoadingLook, ESPMode::ThreadSafe>();
	Look->Style = MakeShared<FBSUIStyle>();
	Look->Style->Load(Interface->bPretendKitMissing);
	Look->ReferenceSize = FVector2f(Interface->ReferenceSize);
	Look->MinScale = Interface->MinScale;
	Look->MaxScale = Interface->MaxScale;
	Look->Boost = Interface->DefaultScaleBoost * FMath::Clamp(UBSUIUserSettings::Get()->InterfaceScale, Interface->MinInterfaceScale, Interface->MaxInterfaceScale);
	Look->MinSheetSize = FVector2f(Interface->MinSheetSize);
	Look->PlateSize = FVector2f(Config->PlateSize);
	Look->PlateFromFoot = Config->PlateFromFoot;
	Look->StillBrightness = Config->StillBrightness;
	Look->StillDrift = Config->StillDrift;
	Look->StillDriftSeconds = Config->StillDriftSeconds;
	Look->ThreadDrawSeconds = Config->ThreadDrawSeconds;
	Look->ThreadRestSeconds = Config->ThreadRestSeconds;
	Look->ThreadFadeSeconds = Config->ThreadFadeSeconds;
	Look->FadeInSeconds = Config->FadeInSeconds;
	Look->FadeOutSeconds = Config->FadeOutSeconds;
	// Every piece, type and colour the screen draws is loaded here, on the game thread: the loading thread only reads.
	Look->bBar = Config->bShowBar;
	Look->LoadShare = Config->BarLoadShare;
	// A cooked game loads a level in seconds, the editor's binaries in most of a minute: the bar's clock is each one's own.
	const bool bCooked = FPlatformProperties::RequiresCookedData();
	Look->LoadSeconds = bCooked ? Config->BarLoadSecondsCooked : Config->BarLoadSeconds;
	Look->PlaceFadeSeconds = Config->PlaceFadeSeconds;
	Look->PlaceGap = Config->PlaceGap;
	UE_LOG(LogBrokenSky, Display, TEXT("Loading: the bar's clock while a level loads is %.0f s (%s game); the place the hero is taken to is %s over the plate"),
		Look->LoadSeconds, bCooked ? TEXT("a cooked") : TEXT("the editor binaries'"), Config->bNamePlace ? TEXT("named") : TEXT("not named"));
	FBSUIStyle& Style = *Look->Style;
	// The logos in the order they are tried (UBSUISettings::GetLogoOrder, D043): the expansion's stand in the top left
	// corner, the old two-line wordmark where the title had it; the kit's pieces only (none drawn: the name in letters).
	TArray<FName> OwnPieces = { FName(TEXT("orn_rule")), FName(TEXT("plate_tooltip")) };
	{
		TArray<FString> Tried;
		for (const FName Id : Interface->GetLogoOrder(false))
		{
			if (Look->NumLogos < FBSLoadingLook::MaxLogos && Style.HasPiece(Id) && Style.Piece(Id).Source != EBSUIPieceSource::Missing)
			{
				const int32 Index = Look->NumLogos++;
				Look->LogoPieces[Index] = Id;
				Look->LogoSizes[Index] = Style.Piece(Id).Size;
				Look->bLogoCorner[Index] = Id != FName(TEXT("logo_title"));
				OwnPieces.Add(Id);
				Tried.Add(Id.ToString());
			}
		}
		Look->LogoWidth = Interface->LoadingLogoWidth;
		Look->LogoInset = Interface->LoadingLogoInset;
		UE_LOG(LogBrokenSky, Display, TEXT("Loading: the logos it may draw, in order: %s (the setting LogoChoice '%s')"),
			Tried.Num() > 0 ? *FString::Join(Tried, TEXT(", ")) : TEXT("none: the name in letters"), *Interface->LogoChoice);
	}
	// Whether the logo, the rule and the plate's edge are drawn as their pictures is decided each time the screen comes (PickLook).
#if WITH_EDITOR
	// A game on the editor's binaries prepares a texture in the background after loading it and draws nothing in its
	// place meanwhile: at the game's start the engine's loading thread then drew the screen without its logo, its rule
	// and the plate's edge (seen 21 Nov 2026, the first picture of a person's start). They are finished here, before
	// the screen is first drawn. A packaged game has its textures prepared and none of this.
	{
		TArray<UTexture*> Unfinished;
		for (const FName Id : OwnPieces)
		{
			UTexture* Texture = Cast<UTexture>(Style.Piece(Id).Brush.GetResourceObject());
			if (Texture && Texture->IsDefaultTexture())
			{
				Unfinished.Add(Texture);
			}
		}
		if (Unfinished.Num() > 0)
		{
			const double Began = FPlatformTime::Seconds();
			FTextureCompilingManager::Get().FinishCompilation(Unfinished);
			UE_LOG(LogBrokenSky, Display, TEXT("Loading: %d of the screen's own pieces were still being prepared by the engine; finished in %.2f s before the screen is drawn"), Unfinished.Num(), FPlatformTime::Seconds() - Began);
		}
	}
#endif
	for (const FName Id : OwnPieces)
	{
		Style.Piece(Id).Brush.GetRenderingResource();
	}
	Style.GetWhiteBrush().GetRenderingResource();
	for (const TCHAR* Name : { TEXT("tip"), TEXT("label"), TEXT("title.game"), TEXT("banner.zone"), TEXT("banner.sub") })
	{
		Style.Type(Name);
	}
	for (const TCHAR* Token : { TEXT("cloak.950"), TEXT("cloak.900"), TEXT("thread.200"), TEXT("thread.300"), TEXT("thread.400"), TEXT("ivory"), TEXT("rune.core"), TEXT("rune.amber") })
	{
		Style.Color(Token);
	}
	GatherLines();
}

namespace
{
	// The Login pan and the loading screen use the same painting. Apply the small
	// stencil once when making the brush, so it moves and dissolves with the wood.
	void PaintSheaftonSign(FImage& View)
	{
		if (View.SizeX != 2560 || View.SizeY != 1440)
		{
			return;
		}
		FImage Stencil;
		const FString Path = FPaths::Combine(FPaths::ProjectContentDir(), TEXT("BrokenSky/Data/SheaftonWheat.jpg"));
		if (!FImageUtils::LoadImage(*Path, Stencil) || Stencil.SizeX != 288 || Stencil.SizeY != 228)
		{
			return;
		}
		Stencil.ChangeFormat(ERawImageFormat::G8, EGammaSpace::sRGB);
		for (int32 Y = 0; Y < Stencil.SizeY; ++Y)
		{
			for (int32 X = 0; X < Stencil.SizeX; ++X)
			{
				const uint8 Ink = Stencil.RawData[Y * Stencil.SizeX + X];
				if (Ink <= 8)
				{
					continue;
				}
				uint8* Wood = View.RawData.GetData() + 4 * ((1043 + Y) * View.SizeX + 1565 + X);
				// Let the grain and the dark seam between the planks show through.
				const float Opacity = (Ink / 255.f) * FMath::Clamp((Wood[2] - 35.f) / 140.f, 0.f, 0.76f);
				Wood[0] = FMath::RoundToInt(FMath::Lerp(float(Wood[0]), 137.f, Opacity));
				Wood[1] = FMath::RoundToInt(FMath::Lerp(float(Wood[1]), 209.f, Opacity));
				Wood[2] = FMath::RoundToInt(FMath::Lerp(float(Wood[2]), 254.f, Opacity));
			}
		}
	}
}

UTexture2D* UBSLoadingSubsystem::LoadStill(const FString& Row) const
{
	if (Row.StartsWith(TEXT("/")))
	{
		return LoadObject<UTexture2D>(nullptr, *Row, nullptr, LOAD_NoWarn | LOAD_Quiet);
	}
	const FString Path = FPaths::Combine(FPaths::ProjectContentDir(), Row);
	FImage Image;
	if (!FPaths::FileExists(Path) || !FImageUtils::LoadImage(*Path, Image) || Image.SizeX <= 0 || Image.SizeY <= 0)
	{
		return nullptr;
	}
	Image.ChangeFormat(ERawImageFormat::BGRA8, EGammaSpace::sRGB);
	if (FPaths::GetCleanFilename(Row) == TEXT("view_09_sheafton.jpg"))
	{
		PaintSheaftonSign(Image);
	}
	UTexture2D* Texture = UTexture2D::CreateTransient(Image.SizeX, Image.SizeY, PF_B8G8R8A8, MakeUniqueObjectName(GetTransientPackage(), UTexture2D::StaticClass(), TEXT("T_Loading_Still")));
	if (!Texture)
	{
		return nullptr;
	}
	FTexture2DMipMap& Mip = Texture->GetPlatformData()->Mips[0];
	void* Target = Mip.BulkData.Lock(LOCK_READ_WRITE);
	FMemory::Memcpy(Target, Image.RawData.GetData(), static_cast<SIZE_T>(Image.SizeX) * Image.SizeY * 4);
	Mip.BulkData.Unlock();
	Texture->SRGB = true;
	Texture->NeverStream = true;
	Texture->LODGroup = TEXTUREGROUP_UI;
	Texture->AddressX = TA_Clamp;
	Texture->AddressY = TA_Clamp;
	Texture->Filter = TF_Bilinear;
	Texture->UpdateResource();
	return Texture;
}

namespace
{
	FSlateBrush ViewBrush(UTexture2D* Texture)
	{
		FSlateBrush Brush;
		Brush.SetResourceObject(Texture);
		Brush.ImageSize = FVector2D(Texture->GetSizeX(), Texture->GetSizeY());
		Brush.DrawAs = ESlateBrushDrawType::Image;
		Brush.GetRenderingResource();
		return Brush;
	}
}

void UBSLoadingSubsystem::ShowTitleViews(bool bShow)
{
	TitleViews.Reset();
	if (!bShow)
	{
		return;
	}
	const UBSLoadingSettings* Config = UBSLoadingSettings::Get();
	for (const FString& File : Config->TitleViews)
	{
		const FString Row = FPaths::Combine(Config->StillsFolder, File);
		if (UTexture2D* Texture = LoadStill(Row))
		{
			TitleViews.Add(ViewBrush(Texture));
		}
		else
		{
			UE_LOG(LogBrokenSky, Warning, TEXT("Title: cannot load %s"), *Row);
		}
	}
}

int32 UBSLoadingSubsystem::NextFromBag(TArray<int32>& Bag, int32 Count, int32& LastTaken)
{
	if (Count <= 0)
	{
		return INDEX_NONE;
	}
	if (Bag.Num() == 0)
	{
		// Every one once, in a new order, before any comes again; and never the one just shown first.
		for (int32 Index = 0; Index < Count; ++Index)
		{
			Bag.Add(Index);
		}
		for (int32 Index = Count - 1; Index > 0; --Index)
		{
			Bag.Swap(Index, Random.RandRange(0, Index));
		}
		if (Count > 1 && Bag.Last() == LastTaken)
		{
			Bag.Swap(0, Count - 1);
		}
	}
	LastTaken = Bag.Pop();
	return LastTaken;
}

int32 UBSLoadingSubsystem::NumStillsFound() const
{
	int32 Found = 0;
	for (const FString& Row : StillRows)
	{
		Found += (Row.StartsWith(TEXT("/")) ? FPackageName::DoesPackageExist(FPackageName::ObjectPathToPackageName(Row)) : FPaths::FileExists(FPaths::Combine(FPaths::ProjectContentDir(), Row))) ? 1 : 0;
	}
	return Found;
}

namespace
{
	/** The hero the player has before him: the one in the world (behind the title that is the saved hero, or the one
	 *  being made), else the one saved in his slot; false when neither is there yet. */
	bool PlayersHeroNow(const UGameInstance* Game, FName& OutRace, bool& bOutFemale, FName& OutClass, const TCHAR*& OutFrom)
	{
		if (!Game)
		{
			return false;
		}
		const APlayerController* Controller = Game->GetFirstLocalPlayerController();
		const IBSNameplateUnit* Plated = Controller ? Cast<IBSNameplateUnit>(Controller->GetPawn()) : nullptr;
		const FBSHeroIdentity* Hero = Plated ? Plated->GetHeroIdentity() : nullptr;
		if (Hero && !Hero->RaceId.IsNone() && !Hero->ClassId.IsNone())
		{
			OutRace = Hero->RaceId;
			bOutFemale = Hero->bFemale;
			OutClass = Hero->ClassId;
			OutFrom = TEXT("the hero before him");
			return true;
		}
		UBSSaveSubsystem* Save = Game->GetSubsystem<UBSSaveSubsystem>();
		if (Save && Save->HasSlot())
		{
			const FBSSaveSummary& Saved = Save->GetSummary();
			if (Saved.bReadable && !Saved.RaceId.IsNone())
			{
				OutRace = Saved.RaceId;
				bOutFemale = Saved.bFemale;
				OutClass = Saved.ClassId;
				OutFrom = TEXT("the hero saved in his slot");
				return true;
			}
		}
		return false;
	}
}

void UBSLoadingSubsystem::PickLook(int32 StillIndex, int32 LineIndex, FBSLoadingCover& Cover)
{
	MakeLook();
	// Whose hero the stills may show (UBSLoadingSettings::HeroStills): with a hero of his own that is not the stills'
	// hero the player gets places only.
	const UBSLoadingSettings* StillConfig = UBSLoadingSettings::Get();
	auto IsHeroStill = [this, StillConfig](int32 Index)
	{
		for (const FString& Piece : StillConfig->HeroStills)
		{
			if (!Piece.IsEmpty() && StillRows[Index].Contains(Piece, ESearchCase::IgnoreCase))
			{
				return true;
			}
		}
		return false;
	};
	FName HeroRace, HeroClass;
	bool bHeroFemale = false;
	const TCHAR* HeroFrom = TEXT("");
	const bool bHeroKnown = PlayersHeroNow(GetGameInstance(), HeroRace, bHeroFemale, HeroClass, HeroFrom);
	const bool bStillsOwn = bHeroKnown && HeroRace == StillConfig->StillHeroRace && HeroClass == StillConfig->StillHeroClass && bHeroFemale == StillConfig->bStillHeroFemale;
	int32 Places = 0, WithHero = 0;
	for (int32 Index = 0; Index < StillRows.Num(); ++Index)
	{
		if (!StillRows[Index].IsEmpty())
		{
			(IsHeroStill(Index) ? WithHero : Places) += 1;
		}
	}
	const bool bPlacesOnly = bHeroKnown && !bStillsOwn && Places > 0 && WithHero > 0;
	const int32 ShownBefore = LastStill;
	if (bPlacesOnly)
	{
		UE_LOG(LogBrokenSky, Display, TEXT("Loading: the player's hero is a %s %s, %s (%s), the stills' hero a %s %s, %s: the %d stills with him in them are left out, the still is one of the %d of places"),
			*HeroRace.ToString(), bHeroFemale ? TEXT("woman") : TEXT("man"), *HeroClass.ToString(), HeroFrom,
			*StillConfig->StillHeroRace.ToString(), StillConfig->bStillHeroFemale ? TEXT("woman") : TEXT("man"), *StillConfig->StillHeroClass.ToString(), WithHero, Places);
	}
	else
	{
		UE_LOG(LogBrokenSky, Display, TEXT("Loading: %s: every still may come (%d of places, %d with the stills' hero)"),
			!bHeroKnown ? TEXT("whose hero the player has is not known yet") : bStillsOwn ? TEXT("the player's hero is the stills' own by race, sex and class") : TEXT("there are no stills of both kinds"), Places, WithHero);
	}
	// The still: the next of the bag that can be read. A row that cannot is said once and not tried again.
	UTexture2D* Texture = nullptr;
	int32 Chosen = INDEX_NONE;
	for (int32 Try = 0; Try < StillRows.Num() * 3 && !Texture; ++Try)
	{
		const bool bAsked = StillRows.IsValidIndex(StillIndex) && Try == 0;
		const int32 Index = bAsked ? StillIndex : NextFromBag(StillBag, StillRows.Num(), LastStill);
		if (!StillRows.IsValidIndex(Index) || StillRows[Index].IsEmpty())
		{
			continue;
		}
		// Places only: a still with the hero is passed over, and so is the place shown last (the bag's own rule
		// against the same still twice running looks at what it gave last, which may be one passed over here).
		if (!bAsked && bPlacesOnly && (IsHeroStill(Index) || (Index == ShownBefore && Places > 1)))
		{
			continue;
		}
		Texture = LoadStill(StillRows[Index]);
		if (Texture)
		{
			Chosen = Index;
			LastStill = Index;
		}
		else
		{
			UE_LOG(LogBrokenSky, Warning, TEXT("Loading: the still '%s' of [/Script/BrokenSky.BSLoadingSettings] cannot be read (a file under Content, or a texture asset): it is left out"), *StillRows[Index]);
			StillRows[Index].Reset();
		}
	}
	Cover.bHeroStill = Chosen != INDEX_NONE && IsHeroStill(Chosen);
	Cover.bHeroOther = bHeroKnown && !bStillsOwn;
	StillBefore = StillTexture;
	StillTexture = Texture;
	Look->bHasStill = Texture != nullptr;
	Look->Still = FSlateBrush();
	if (Texture)
	{
		Look->StillSize = FVector2f(static_cast<float>(Texture->GetSizeX()), static_cast<float>(Texture->GetSizeY()));
		Look->Still = ViewBrush(Texture);
	}
	// A new hero's first screen says how to take the first steps, not a line about a thing he meets hours later
	// (22 Nov 2026: "Crate of Ground Lenses" stood there). Asked for by number, a line is shown as asked.
	const UBSLoadingSettings* Config = UBSLoadingSettings::Get();
	// A line put together from pieces is composed in the language it was gathered in: gathered again after a change of language.
	const UBSKeyMap* KeyMap = UBSKeyMap::Get(this);
	if (GBSLoadingLinesLanguage != FBSText::Serial() || GBSLoadingLinesKeys != (KeyMap ? KeyMap->GetSerial() : -1))
	{
		GatherLines();
	}
	const bool bNewHero = !Lines.IsValidIndex(LineIndex) && !Config->NewHeroLine.IsEmpty() && Cover.Reason == Config->NewHeroReason;
	const int32 Line = bNewHero ? INDEX_NONE : Lines.IsValidIndex(LineIndex) ? LineIndex : NextFromBag(LineBag, Lines.Num(), LastLine);
	if (bNewHero)
	{
		Look->Label = Config->TipLabel;
		Look->Line = UBSKeyMap::FillKeys(this, Config->NewHeroLine);
	}
	else if (Lines.IsValidIndex(Line))
	{
		LastLine = Line;
		Look->Label = Lines[Line].Label;
		Look->Line = Lines[Line].Text;
	}
	else
	{
		Look->Label.Reset();
		Look->Line.Reset();
	}
	// The screen's own pieces, checked here on the game thread each time it comes: a picture that cannot be drawn yet is
	// drawn as its plain stand-in (the name in letters, a thin gold line, the plate's edge as a gold line), never as nothing.
	{
		FBSUIStyle& Style = *Look->Style;
		// The first logo that can be drawn now: a logo in the kit that cannot be drawn gives way to the next, never an empty plate.
		int32 Pick = INDEX_NONE;
		for (int32 Index = 0; Index < Look->NumLogos && Pick == INDEX_NONE; ++Index)
		{
			Pick = Style.IsDrawable(Look->LogoPieces[Index]) ? Index : INDEX_NONE;
		}
		Look->LogoPick = Pick;
		Cover.Logo = Pick == INDEX_NONE ? FString(TEXT("letters")) : Look->LogoPieces[Pick].ToString();
		Look->bRulePiece = Style.IsDrawable(TEXT("orn_rule"));
		Look->bPlatePiece = Style.IsDrawable(TEXT("plate_tooltip"));
		Cover.bPiecesWhole = Pick != INDEX_NONE && Look->bRulePiece && Look->bPlatePiece;
		Cover.Pieces = FString::Printf(TEXT("the logo %s, the rule %s, the plate's edge %s"), Pick != INDEX_NONE ? *FString::Printf(TEXT("drawn (%s)"), *Cover.Logo) : TEXT("in letters"),
			Look->bRulePiece ? TEXT("drawn") : TEXT("as a plain line"), Look->bPlatePiece ? TEXT("drawn") : TEXT("as a plain line"));
	}
	++Look->Serial;
	Cover.Still = Chosen == INDEX_NONE ? TEXT("none (the cloth alone)") : StillRows[Chosen];
	Cover.StillIndex = Chosen;
	Cover.LineIndex = Line;
	Cover.Label = Look->Label;
	Cover.Line = Look->Line;
}

// ---------------------------------------------------------------------------------------------- coming and going

bool UBSLoadingSubsystem::Cover(const FString& Reason, float MaxWaitSeconds, TFunction<void()> Action, bool bForce, bool bAtOnce, float DarkSeconds)
{
	if ((!bEnabled && !bForce) || !FSlateApplication::IsInitialized())
	{
		return false;
	}
	const double Now = FPlatformTime::Seconds();
	const UBSLoadingSettings* Config = UBSLoadingSettings::Get();
	if (Phase == EPhase::Idle)
	{
		FBSLoadingCover& New = Covers.AddDefaulted_GetRef();
		New.Reason = Reason;
		PickLook(INDEX_NONE, INDEX_NONE, New);
		Look->MoviePaints = 0;
		Look->GamePaints = 0;
		Look->ResetBarCount();
		Look->FadeInSeconds = Config->FadeInSeconds;
		Look->FadeOutSeconds = Config->FadeOutSeconds;
		Look->DarkSeconds = bAtOnce ? 0.f : FMath::Max(DarkSeconds, 0.f);
		Look->FadeInStart = bAtOnce ? Now - Config->FadeInSeconds : Now;
		Look->FadeOutStart = -1.0;
		Look->BarFloor = 0.f;
		Look->LoadFrom = -1.0;
		BarBase = 0.f;
		MovesUnder = 0;
		CapFrom = Now;
		Phase = EPhase::Coming;
		ComeAt = Now;
		MaxWait = MaxWaitSeconds;
		ShowUntil = -1.0;
		Actions.Reset();
		// A new screen names no place until the hero stands where it takes him.
		Look->Place.Reset();
		Look->Region.Reset();
		Look->PlaceFrom = -1.0;
		bNamesPlace = static_cast<bool>(Action);
		if (Action)
		{
			Actions.Add(MoveTemp(Action));
		}
		AttachWidget();
		BlockInput(true);
		UE_LOG(LogBrokenSky, Display, TEXT("Loading: the screen comes (%s): the still %s; line %d of %d, '%s: %s'; %s"), *Reason, *New.Still, New.LineIndex + 1, Lines.Num(), *New.Label, *New.Line, *New.Pieces);
		return true;
	}

	// It is up already (or going): the same screen stays for this too, and waits for the world anew.
	FBSLoadingCover& Is = Covers.Last();
	Is.Reason += TEXT(", then ") + Reason;
	MaxWait = FMath::Max(MaxWait, MaxWaitSeconds);
	if (Phase == EPhase::Lifting)
	{
		Look->FadeOutStart = -1.0;
		Look->FadeInStart = Now - Look->ComeSeconds();
		Phase = EPhase::Up;
		BlockInput(true);
	}
	UE_LOG(LogBrokenSky, Display, TEXT("Loading: the screen stays (%s)"), *Reason);
	if (Phase == EPhase::Coming)
	{
		if (Action)
		{
			Actions.Add(MoveTemp(Action));
			bNamesPlace = true;
		}
		return true;
	}
	if (Action)
	{
		Actions.Add(MoveTemp(Action));
		RunAction();
		bNamesPlace = true;
		NameHeroPlace(TEXT("the hero was moved behind the screen"));
	}
	WaitFrom = Now;
	ShowUntil = -1.0;
	ResetReady(Now);
	return true;
}

void UBSLoadingSubsystem::ShowPlace(const FString& Name, const FString& Region)
{
	if (!Look.IsValid())
	{
		return;
	}
	Look->Place = Name;
	Look->Region = Region;
	Look->PlaceFrom = Name.IsEmpty() ? -1.0 : FPlatformTime::Seconds();
	if (Covers.Num() > 0)
	{
		Covers.Last().Place = Name;
		Covers.Last().Region = Region;
	}
	UE_LOG(LogBrokenSky, Display, TEXT("Loading: a test names the place over the plate: '%s', in '%s'"), *Name, *Region);
}

float UBSLoadingSubsystem::GetBarClockSeconds() const
{
	return Look.IsValid() ? Look->LoadSeconds : 0.f;
}

void UBSLoadingSubsystem::NameHeroPlace(const TCHAR* Why)
{
	UWorld* World = GetGameInstance() ? GetGameInstance()->GetWorld() : nullptr;
	const APlayerController* Controller = World ? World->GetFirstPlayerController() : nullptr;
	if (const APawn* Hero = Controller ? Controller->GetPawn() : nullptr)
	{
		NamePlace(Hero->GetActorLocation(), Why);
	}
}

void UBSLoadingSubsystem::NamePlace(const FVector& Where, const TCHAR* Why)
{
	if (!UBSLoadingSettings::Get()->bNamePlace || !Look.IsValid() || Covers.Num() == 0 || Phase == EPhase::Idle)
	{
		return;
	}
	// The place's banner's own rule (UBSUISubsystem::DescribePlaceAt): the smallest place big enough for a banner that
	// holds the point, and its region; outside every such place the region alone.
	UWorld* World = GetGameInstance() ? GetGameInstance()->GetWorld() : nullptr;
	const UBSUISubsystem* Interface = World ? UBSUISubsystem::Get(World) : nullptr;
	FString Name, Region;
	if (!Interface || !Interface->DescribePlaceAt(Where, Name, Region))
	{
		// A second move to nowhere known: the first move's name must not stay on the plate (the reviewer's read of wave 1).
		Look->Place.Reset();
		Look->Region.Reset();
		Look->PlaceFrom = -1.0;
		Covers.Last().Place.Reset();
		Covers.Last().Region.Reset();
		UE_LOG(LogBrokenSky, Display, TEXT("Loading: no place is known at (%.0f, %.0f) (%s): the screen names none"), Where.X, Where.Y, Why);
		return;
	}
	if (Name.IsEmpty())
	{
		// Between places: the region is the name.
		Name = Region;
		Region.Reset();
	}
	if (Name == Look->Place && Region == Look->Region)
	{
		return;
	}
	Look->Place = Name;
	Look->Region = Region;
	// Named while the screen is still coming (or for a move that came with no fade): it comes with the screen.
	Look->PlaceFrom = Phase == EPhase::Coming ? Look->FadeInStart.load() + Look->DarkSeconds.load() : FPlatformTime::Seconds();
	Covers.Last().Place = Name;
	Covers.Last().Region = Region;
	UE_LOG(LogBrokenSky, Display, TEXT("Loading: the screen names where the hero is taken: '%s'%s (%s, at %.0f, %.0f)"), *Name,
		Region.IsEmpty() ? TEXT("") : *FString::Printf(TEXT(", in '%s'"), *Region), Why, Where.X, Where.Y);
}

void UBSLoadingSubsystem::ShowOnly(int32 StillIndex, int32 LineIndex, float Seconds)
{
	if (Phase != EPhase::Idle || !FSlateApplication::IsInitialized())
	{
		UE_LOG(LogBrokenSky, Warning, TEXT("Loading: the screen is up already; it is not shown again on top of itself"));
		return;
	}
	const double Now = FPlatformTime::Seconds();
	const UBSLoadingSettings* Config = UBSLoadingSettings::Get();
	FBSLoadingCover& New = Covers.AddDefaulted_GetRef();
	New.Reason = TEXT("a test shows the screen");
	New.bShownOnly = true;
	PickLook(StillIndex, LineIndex, New);
	Look->MoviePaints = 0;
	Look->GamePaints = 0;
	Look->ResetBarCount();
	Look->DarkSeconds = 0.f;
	Look->FadeInStart = Now;
	Look->FadeOutStart = -1.0;
	Look->BarFloor = 0.f;
	Look->LoadFrom = -1.0;
	Phase = EPhase::Coming;
	ComeAt = Now;
	CapFrom = Now;
	ShowUntil =Now + Config->FadeInSeconds + FMath::Max(Seconds, 0.1f);
	Actions.Reset();
	Look->Place.Reset();
	Look->Region.Reset();
	Look->PlaceFrom = -1.0;
	bNamesPlace = false;
	AttachWidget();
	BlockInput(true);
	UE_LOG(LogBrokenSky, Display, TEXT("Loading: the screen comes (%s, for %.1f s): the still %s; line %d of %d, '%s: %s'"), *New.Reason, Seconds, *New.Still, New.LineIndex + 1, Lines.Num(), *New.Label, *New.Line);
}

void UBSLoadingSubsystem::AttachWidget()
{
	UGameViewportClient* Viewport = GEngine ? GEngine->GameViewport.Get() : nullptr;
	// On the game's first frame the viewport has no overlay yet (the engine gives it the overlay and the layer manager
	// together): adding then is an engine ensure and is lost, so wait for a later tick (OnSlatePreTick tries each one).
	if (!Viewport || !Look.IsValid() || !Viewport->GetGameLayerManager().IsValid())
	{
		return;
	}
	if (!Widget.IsValid())
	{
		Widget = SNew(SBSLoadingScreen, Look.ToSharedRef(), false);
	}
	if (WidgetViewport.Get() != Viewport)
	{
		// Over everything the game puts on its picture (the interface's root is at 10).
		Viewport->AddViewportWidgetContent(Widget.ToSharedRef(), 10000);
		WidgetViewport = Viewport;
	}
}

void UBSLoadingSubsystem::DetachWidget()
{
	if (UGameViewportClient* Viewport = WidgetViewport.Get())
	{
		if (Widget.IsValid())
		{
			Viewport->RemoveViewportWidgetContent(Widget.ToSharedRef());
		}
	}
	WidgetViewport.Reset();
}

void UBSLoadingSubsystem::BlockInput(bool bBlock)
{
	if (bBlock == bInputBlocked || !FSlateApplication::IsInitialized())
	{
		return;
	}
	if (bBlock)
	{
		if (!Input.IsValid())
		{
			Input = MakeShared<FBSLoadingInput>();
		}
		FSlateApplication::Get().RegisterInputPreProcessor(Input, 0);
		// Whatever was held when the screen came is let go for the game: a hero does not walk on behind the screen, and
		// no mouse button is "down" when it lifts unless it is pressed again (the camera reads IsInputKeyDown). A key
		// still under the finger afterwards comes back by its own repeat; a mouse button has to be pressed anew.
		UWorld* World = GetGameInstance() ? GetGameInstance()->GetWorld() : nullptr;
		if (APlayerController* Controller = World ? World->GetFirstPlayerController() : nullptr)
		{
			Controller->FlushPressedKeys();
		}
	}
	else if (Input.IsValid())
	{
		FSlateApplication::Get().UnregisterInputPreProcessor(Input);
	}
	bInputBlocked = bBlock;
}

void UBSLoadingSubsystem::RunAction()
{
	TArray<TFunction<void()>> Now = MoveTemp(Actions);
	Actions.Reset();
	bRunningAction = true;
	for (TFunction<void()>& Action : Now)
	{
		if (Action)
		{
			Action();
		}
	}
	bRunningAction = false;
}

void UBSLoadingSubsystem::ResetReady(double Now)
{
	ReadySince = -1.0;
	FirstReady = -1.0;
	ReadyFrames = 0;
	LastGrassPatches = -1;
	GrassChangedAt = Now;
	LandSince = -1.0;
	SpawnAt = Now;
	LastMeasureAt = 0.0;
	// Nothing of the last world's measures counts for this one (the bar reads them).
	Last = FBSLoadingMeasure();
}

void UBSLoadingSubsystem::Lift(double Now, bool bReady)
{
	const UBSLoadingSettings* Config = UBSLoadingSettings::Get();
	FBSLoadingCover& Is = Covers.Last();
	Is.WholeSeconds = static_cast<float>(Now - WholeAt);
	Is.Measures = Last.Describe();
	if (Is.bShownOnly)
	{
		UE_LOG(LogBrokenSky, Display, TEXT("Loading: the screen lifts: it was only shown (a test), whole for %.1f s"), Is.WholeSeconds);
	}
	else if (bReady)
	{
		Is.bLiftedReady = true;
		Is.ReadyAfter = static_cast<float>(ReadySince - WaitFrom);
		UE_LOG(LogBrokenSky, Display, TEXT("Loading: the screen lifts: the world was ready %.1f s after the screen was whole and stayed ready for %.1f s (%d frames drawn); whole for %.1f s; %s"),
			Is.ReadyAfter, Now - ReadySince, ReadyFrames, Is.WholeSeconds, *Is.Measures);
	}
	else
	{
		Is.bTimedOut = true;
		Is.MovesUnder = MovesUnder;
		Is.bCapped = Now - CapFrom >= FMath::Max(MaxWait, Config->MaxCoverSeconds) - 0.01;
		Is.NotReady = Last.IsReady() ? FString::Printf(TEXT("ready only for the last %.1f s, which is not yet settled"), Now - ReadySince) : Last.DescribeMissing();
		const FString Longest = Is.bCapped
			? FString::Printf(TEXT("the longest a screen may stay, %.0f s after it was whole or its level was loaded (the hero was moved under it %d times)"), FMath::Max(MaxWait, Config->MaxCoverSeconds), MovesUnder)
			: FString::Printf(TEXT("the longest wait of %.0f s"), MaxWait);
		UE_LOG(LogBrokenSky, Warning, TEXT("Loading: NOT ready after %s: %s. The screen lifts anyway; %s"), *Longest, *Is.NotReady, *Is.Measures);
	}
	Look->BarFloor = 1.f;
	Look->LoadFrom = -1.0;
	Look->FadeOutSeconds = Config->FadeOutSeconds;
	Look->FadeOutStart = Now;
	Phase = EPhase::Lifting;
	LiftAt = Now;
	Holds.Reset();
	BlockInput(false);
	if (!ShotPrefix.IsEmpty())
	{
		AskShot(FString::Printf(TEXT("%s_%02d_lifting"), *ShotPrefix, Covers.Num()), Now + Config->FadeOutSeconds * 0.5, TEXT("half way through its fade"));
	}
}

void UBSLoadingSubsystem::Gone(double Now)
{
	FBSLoadingCover& Is = Covers.Last();
	Is.UpSeconds = static_cast<float>(Now - ComeAt);
	Is.bGone = true;
	Is.MoviePaints += Look->MoviePaints.load();
	Is.GamePaints = Look->GamePaints.load();
	Is.BarPaints = Look->BarPaints.load();
	Is.BarRises = Look->BarRises.load();
	Is.BarFalls = Look->BarFalls.load();
	Is.BarMovieRises = Look->BarMovieRises.load();
	Is.BarFirst = Look->BarFirst.load();
	Is.BarLast = Look->BarLast.load();
	UE_LOG(LogBrokenSky, Display, TEXT("Loading: the bar was drawn %d times under this screen: at %.0f percent first and %.0f last; farther than at the paint before %d times (%d of them between paints of the engine's loading thread), less far %d times"),
		Is.BarPaints, FMath::Max(Is.BarFirst, 0.f) * 100.f, FMath::Max(Is.BarLast, 0.f) * 100.f, Is.BarRises, Is.BarMovieRises, Is.BarFalls);
	Phase = EPhase::Idle;
	DetachWidget();
	UE_LOG(LogBrokenSky, Display, TEXT("Loading: the screen is gone: up %.1f s (whole %.1f s) for '%s'; drawn %d times over the game's picture, %d times by the engine's loading thread"),
		Is.UpSeconds, Is.WholeSeconds, *Is.Reason, Is.GamePaints, Is.MoviePaints);
	if (!ShotPrefix.IsEmpty())
	{
		for (int32 Index = 0; Index < 3; ++Index)
		{
			AskShot(FString::Printf(TEXT("%s_%02d_lifted_%d"), *ShotPrefix, Covers.Num(), Index + 1), Now + 0.25 * Index, TEXT("after the screen was gone"));
		}
		// And one three seconds later to hold them against: what is in it and not in the first popped in after the lift.
		AskShot(FString::Printf(TEXT("%s_%02d_settled"), *ShotPrefix, Covers.Num()), Now + 3.0, TEXT("three seconds after the screen was gone"));
	}
}

void UBSLoadingSubsystem::AskShot(const FString& Name, double At, const FString& What)
{
	FShot Shot;
	Shot.File = FPaths::ConvertRelativePathToFull(FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("Tests"), Name + TEXT(".png")));
	Shot.At = At;
	Shot.What = What;
	Shots.Add(Shot);
}

void UBSLoadingSubsystem::TickShots(double Now)
{
	if (Shots.Num() == 0 || Now < Shots[0].At || FScreenshotRequest::IsScreenshotRequested())
	{
		return;
	}
	const FShot Shot = Shots[0];
	Shots.RemoveAt(0);
	FScreenshotRequest::RequestScreenshot(Shot.File, true, false);
	UE_LOG(LogBrokenSky, Display, TEXT("Loading: picture %s, %s: asked %.2f s after the screen %s"), *FPaths::GetCleanFilename(Shot.File), *Shot.What,
		Phase == EPhase::Idle ? Now - (LiftAt + Look->FadeOutSeconds) : Now - WholeAt, Phase == EPhase::Idle ? TEXT("was gone") : TEXT("was whole"));
}

// ---------------------------------------------------------------------------------------------- level loads

void UBSLoadingSubsystem::OnPreLoadMap(const FString& MapName)
{
	if (bEnabled && Phase == EPhase::Idle)
	{
		Cover(FString::Printf(TEXT("the level %s is being opened"), *FPaths::GetBaseFilename(MapName)), UBSLoadingSettings::Get()->MaxWaitStartSeconds, nullptr, false, true);
	}
}

void UBSLoadingSubsystem::OnPrepareMovie()
{
	// The engine is about to load a level and asks what its loading thread shall draw meanwhile: this screen.
	if (bEnabled && Phase == EPhase::Idle)
	{
		Cover(TEXT("a level is being opened"), UBSLoadingSettings::Get()->MaxWaitStartSeconds, nullptr, false, true);
	}
	if (Phase == EPhase::Idle || !Look.IsValid() || !GetMoviePlayer())
	{
		return;
	}
	FLoadingScreenAttributes Attributes;
	Attributes.bAutoCompleteWhenLoadingCompletes = true;
	Attributes.bMoviesAreSkippable = false;
	Attributes.bWaitForManualStop = false;
	Attributes.bAllowEngineTick = false;
	Attributes.MinimumLoadingScreenDisplayTime = 0.f;
	Attributes.WidgetLoadingScreen = SNew(SBSLoadingScreen, Look.ToSharedRef(), true);
	// The bar goes on the clock while the level loads (FBSLoadingLook::BarAt).
	Look->LoadFrom = FPlatformTime::Seconds();
	GetMoviePlayer()->SetupLoadingScreen(Attributes);
	UE_LOG(LogBrokenSky, Display, TEXT("Loading: the engine's loading thread draws the screen while the level loads"));
}

void UBSLoadingSubsystem::OnPostLoadMap(UWorld* World)
{
	if (Phase == EPhase::Idle)
	{
		if (bEnabled)
		{
			Cover(FString::Printf(TEXT("the level %s was opened"), World ? *World->GetMapName() : TEXT("?")), UBSLoadingSettings::Get()->MaxWaitStartSeconds, nullptr, false, true);
		}
		return;
	}
	const double Now = FPlatformTime::Seconds();
	Covers.Last().MoviePaints += Look->MoviePaints.exchange(0);
	UE_LOG(LogBrokenSky, Display, TEXT("Loading: the level %s is loaded %.1f s after the screen came; the engine's loading thread drew the screen %d times; now the world is waited for"),
		World ? *World->GetMapName() : TEXT("?"), Now - ComeAt, Covers.Last().MoviePaints);
	if (Phase == EPhase::Lifting)
	{
		Look->FadeOutStart = -1.0;
		Phase = EPhase::Up;
		BlockInput(true);
	}
	// The bar stays where the load's clock brought it; from now on the measures fill it.
	Look->BarFloor = Look->BarAt(Now);
	const double LoadBegan = Look->LoadFrom.load();
	Look->LoadFrom = -1.0;
	BarBase = Look->BarFloor.load();
	UE_LOG(LogBrokenSky, Display, TEXT("Loading: the bar stood at %.0f percent as the level came in (%.1f s on its clock of %.0f s; it goes towards %.0f percent while a level loads)"),
		BarBase * 100.f, LoadBegan >= 0.0 ? Now - LoadBegan : 0.0, Look->LoadSeconds, Look->LoadShare * 100.f);
	if (Covers.Num() > 0 && LoadBegan >= 0.0)
	{
		FBSLoadingCover& Was = Covers.Last();
		Was.BarAtLevel = BarBase;
		Was.LevelLoadSeconds = static_cast<float>(Now - LoadBegan);
		Was.BarClockSeconds = Look->LoadSeconds;
		Was.BarLoadShare = Look->LoadShare;
	}
	WaitFrom = Now;
	CapFrom = Now;
	MaxWait = FMath::Max(MaxWait, UBSLoadingSettings::Get()->MaxWaitStartSeconds);
	ResetReady(Now);
}

void UBSLoadingSubsystem::OnActorSpawned(AActor* Actor)
{
	const APawn* Pawn = Cast<APawn>(Actor);
	if (!Pawn)
	{
		return;
	}
	// Somebody appeared: near the hero it is seen, far away it is not.
	const UWorld* World = Pawn->GetWorld();
	const APlayerController* Controller = World ? World->GetFirstPlayerController() : nullptr;
	const APawn* Hero = Controller ? Controller->GetPawn() : nullptr;
	if (!Hero || Hero == Pawn || FVector::Dist2D(Hero->GetActorLocation(), Pawn->GetActorLocation()) <= UBSLoadingSettings::Get()->NearDistance)
	{
		SpawnAt = FPlatformTime::Seconds();
	}
}

// ---------------------------------------------------------------------------------------------- what "ready" is

FBSLoadingMeasure UBSLoadingSubsystem::MeasureNow()
{
	const UBSLoadingSettings* Config = UBSLoadingSettings::Get();
	const double Now = FPlatformTime::Seconds();
	FBSLoadingMeasure Is;
	UWorld* World = GetGameInstance() ? GetGameInstance()->GetWorld() : nullptr;
	Is.bWorld = World && World->HasBegunPlay();
	const APlayerController* Controller = World ? World->GetFirstPlayerController() : nullptr;
	// A hold (HoldWhile: a trip whose hero has not come where the server put him) counts as the hero not ready.
	Is.bHero = Controller && Controller->GetPawn() && !IsHeld();
	// What the engine itself still prepares: shaders being compiled, textures and meshes being built (a game on the
	// editor's binaries; a packaged game has them built and this is nought).
	Is.Preparing = FAssetCompilingManager::Get().GetNumRemainingAssets();
	// Textures and meshes for which the streamer has asked for more detail (or less) and not got it yet.
	for (TObjectIterator<UStreamableRenderAsset> It; It; ++It)
	{
		if (!It->HasAnyFlags(RF_ClassDefaultObject) && It->HasPendingInitOrStreaming())
		{
			++Is.Streaming;
		}
	}
	if (World)
	{
		for (const ULevelStreaming* Level : World->GetStreamingLevels())
		{
			Is.Levels += (Level && Level->IsStreamingStatePending()) ? 1 : 0;
		}
		// The grass: the land grows it in patches round the camera, a few each frame; a patch is made at once and the
		// blades in it are worked out by a task of its own (ALandscapeProxy::AsyncFoliageTasks). It has grown when no
		// such task is under way, every patch stands drawn and their number has not changed for a while. A patch the
		// land has let go (destroyed, no longer registered, waiting for the garbage collector) draws nothing and is not
		// waited for: on 22 Nov 2026 4 and then 53 such patches were counted as "being built" for up to a minute and
		// held two lifts to the longest wait while the world was ready.
		for (TActorIterator<ALandscapeProxy> It(World); It; ++It)
		{
			Is.bLand = true;
			Is.GrassBuilding += It->AsyncFoliageTasks.Num();
		}
		if (Is.bLand)
		{
			for (TObjectIterator<UHierarchicalInstancedStaticMeshComponent> It; It; ++It)
			{
				const UHierarchicalInstancedStaticMeshComponent* Patch = *It;
				if (Patch->GetWorld() != World || !Cast<ALandscapeProxy>(Patch->GetOwner()))
				{
					continue;
				}
				if (!IsValid(Patch) || Patch->IsBeingDestroyed() || !Patch->IsRegistered())
				{
					++Is.GrassLetGo;
				}
				else if (Patch->IsRenderStateCreated() && !Patch->IsAsyncBuilding())
				{
					++Is.GrassPatches;
				}
				else
				{
					++Is.GrassBuilding;
				}
			}
		}
	}
	if (Is.GrassPatches + Is.GrassBuilding != LastGrassPatches)
	{
		LastGrassPatches = Is.GrassPatches + Is.GrassBuilding;
		GrassChangedAt = Now;
	}
	Is.GrassQuiet = static_cast<float>(Now - GrassChangedAt);
	Is.SpawnQuiet = static_cast<float>(Now - SpawnAt);
	Is.bPeople = Is.SpawnQuiet >= Config->SpawnQuietSeconds;
	if (!Is.bLand)
	{
		Is.bGrass = true;
	}
	else if (Is.GrassPatches > 0)
	{
		Is.bGrass = Is.GrassBuilding == 0 && Is.GrassQuiet >= Config->GrassQuietSeconds;
		LandSince = -1.0;
	}
	else
	{
		// Land with no grass at all: bare land, or grass that has not begun. It is given a while once all else is ready.
		const bool bElse = Is.bWorld && Is.bHero && Is.Preparing == 0 && Is.Streaming == 0 && Is.Levels == 0 && Is.GrassBuilding == 0;
		if (!bElse)
		{
			LandSince = -1.0;
		}
		else if (LandSince < 0.0)
		{
			LandSince = Now;
		}
		Is.bGrass = bElse && Now - LandSince >= Config->GrassNoneSeconds;
	}
	return Is;
}

void UBSLoadingSubsystem::WatchHero(double Now, UWorld* World)
{
	const UBSLoadingSettings* Config = UBSLoadingSettings::Get();
	const APlayerController* Controller = World ? World->GetFirstPlayerController() : nullptr;
	APawn* Hero = Controller ? Controller->GetPawn() : nullptr;
	if (!Hero)
	{
		WatchedHero.Reset();
		return;
	}
	const FVector At = Hero->GetActorLocation();
	if (WatchedHero.Get() == Hero)
	{
		// Further in one frame than anything of his own carries him: he was moved.
		const double Moved = FVector::Dist(At, WatchedAt);
		if (Moved > Config->FarMoveDistance)
		{
			if (Phase != EPhase::Idle)
			{
				UE_LOG(LogBrokenSky, Display, TEXT("Loading: under the screen the hero was moved %.0f m (the screen was %.0f percent whole): the world is waited for anew"), Moved / 100.0,
					Look.IsValid() ? Look->AlphaAt(Now) * 100.f : 0.f);
				WaitFrom = Now;
				++MovesUnder;
				ResetReady(Now);
				if (bNamesPlace)
				{
					NamePlace(At, TEXT("he was moved again under the screen"));
				}
			}
			else if (bEnabled && bFarMoves)
			{
				// Not known beforehand: the screen comes at once, in the same frame, with no fade.
				if (Cover(FString::Printf(TEXT("the hero was moved %.0f m at once"), Moved / 100.0), Config->MaxWaitMoveSeconds, nullptr, false, true))
				{
					bNamesPlace = true;
					NamePlace(At, TEXT("he was moved far at once"));
					// A place's banner begun in this frame or the last one, before the screen came, is shown after it instead.
					if (UBSUISubsystem* Interface = UBSUISubsystem::Get(World))
					{
						Interface->TakeBackPlaceBanner(0.25f, At);
					}
				}
			}
		}
	}
	WatchedHero = Hero;
	WatchedAt = At;

	// A dead hero who will stand again far away: the screen comes a moment before he is moved.
	if (bEnabled && Phase == EPhase::Idle)
	{
		const UBSCombatSubsystem* Combat = UBSCombatSubsystem::Get(World);
		const float Left = Combat ? Combat->GetPlayerReviveLeft() : 0.f;
		if (Left > 0.f && Left <= Config->ReviveLeadSeconds + Config->FadeInSeconds)
		{
			FString Place;
			const FVector Where = Combat->FindRevivePoint(At, Place);
			const double Away = FVector::Dist2D(Where, At);
			if (Away > Config->FarMoveDistance && Cover(FString::Printf(TEXT("the fallen hero stands again at %s, %.0f m away"), *Place, Away / 100.0), Config->MaxWaitMoveSeconds, nullptr))
			{
				bNamesPlace = true;
				NamePlace(Where, TEXT("where the fallen hero will stand again"));
			}
		}
	}
}

// ---------------------------------------------------------------------------------------------- every frame

void UBSLoadingSubsystem::OnSlatePreTick(float DeltaTime)
{
	// After the world's own tick and before the picture's interface is drawn: what is decided here holds for this frame.
	const double Now = FPlatformTime::Seconds();
	const UBSLoadingSettings* Config = UBSLoadingSettings::Get();
	if (bMessagesOff && GAreScreenMessagesEnabled)
	{
		GAreScreenMessagesEnabled = false;
	}
	UWorld* World = GetGameInstance() ? GetGameInstance()->GetWorld() : nullptr;
	if (World != SpawnWorld.Get())
	{
		if (UWorld* Old = SpawnWorld.Get())
		{
			Old->RemoveOnActorSpawnedHandler(SpawnHandle);
		}
		SpawnWorld = World;
		SpawnAt = Now;
		if (World)
		{
			SpawnHandle = World->AddOnActorSpawnedHandler(FOnActorSpawned::FDelegate::CreateUObject(this, &UBSLoadingSubsystem::OnActorSpawned));
		}
	}
	WatchHero(Now, World);

	if (Phase != EPhase::Idle)
	{
		AttachWidget();
	}
	// Whole only once it is on the game's picture (AttachWidget waits for the viewport's overlay on the first frame): what
	// is held back is never done before it is hidden. A game with no viewport of its own draws nothing anyway.
	const bool bOnPicture = WidgetViewport.IsValid() || !(GEngine && GEngine->GameViewport);
	if (Phase == EPhase::Coming && bOnPicture && Now - Look->FadeInStart >= Look->ComeSeconds())
	{
		// Whole: what was held back is done now, behind the screen.
		Phase = EPhase::Up;
		WholeAt = Now;
		WaitFrom = Now;
		CapFrom = Now;
		BarBase = Look->BarFloor.load();
		const bool bMoves = Actions.Num() > 0;
		RunAction();
		ResetReady(Now);
		if (bMoves)
		{
			// The action has put the hero where the screen takes him (Enter the World, Continue): name it.
			NameHeroPlace(TEXT("the hero was moved behind the screen"));
		}
		if (!ShotPrefix.IsEmpty())
		{
			AskShot(FString::Printf(TEXT("%s_%02d_screen"), *ShotPrefix, Covers.Num()), Now + 0.9, TEXT("the screen itself"));
		}
	}
	else if (Phase == EPhase::Up)
	{
		if (ShowUntil >= 0.0)
		{
			if (Now >= ShowUntil)
			{
				Lift(Now, false);
			}
		}
		else
		{
			if (Now - LastMeasureAt >= Config->MeasureEverySeconds)
			{
				LastMeasureAt = Now;
				Last = MeasureNow();
				if (!Last.IsReady())
				{
					ReadySince = -1.0;
					ReadyFrames = 0;
				}
				else if (ReadySince < 0.0)
				{
					ReadySince = Now;
					ReadyFrames = 0;
				}
			}
			if (ReadySince >= 0.0)
			{
				++ReadyFrames;
			}
			// The bar: what the measures say, and a slow creep so that it never stands still while the world is waited for.
			{
				const float Settle = ReadySince >= 0.0 ? FMath::Clamp(static_cast<float>(Now - ReadySince) / FMath::Max(Config->SettleSeconds, 0.05f), 0.f, 1.f) : 0.f;
				const float Creep = 0.5f * (1.f - FMath::Exp(-static_cast<float>(Now - WaitFrom) / 8.f));
				const float Said = FMath::Clamp(FMath::Max(0.85f * Last.Share() + 0.15f * Settle, Creep), 0.f, 0.98f);
				const float Wanted = BarBase + (1.f - BarBase) * Said;
				if (Wanted > Look->BarFloor.load())
				{
					Look->BarFloor = Wanted;
				}
			}
			const bool bSettled = ReadySince >= 0.0 && Now - ReadySince >= Config->SettleSeconds && ReadyFrames >= Config->SettleFrames;
			if (bSettled && Now - WholeAt >= Config->MinSeconds)
			{
				Lift(Now, true);
			}
			else if (Now - WaitFrom >= MaxWait || Now - CapFrom >= FMath::Max(MaxWait, Config->MaxCoverSeconds))
			{
				Lift(Now, false);
			}
			else if (Now - LastProgressAt >= 5.0)
			{
				LastProgressAt = Now;
				UE_LOG(LogBrokenSky, Display, TEXT("Loading: waiting %.0f s of at most %.0f: %s"), Now - WaitFrom, MaxWait, *Last.Describe());
			}
		}
	}
	else if (Phase == EPhase::Lifting && Now - LiftAt >= Look->FadeOutSeconds)
	{
		Gone(Now);
	}
	TickShots(Now);
}

void UBSLoadingSubsystem::LogState() const
{
	static const TCHAR* const PhaseWords[] = { TEXT("not up"), TEXT("coming"), TEXT("up, waiting for the world"), TEXT("lifting") };
	UE_LOG(LogBrokenSky, Display, TEXT("BSLoadingState: the loading screen is %s in this run and %s now; the engine's own on-screen lines are %s (GAreScreenMessagesEnabled %d); far moves are %s; %d lines, %d stills named, %d found; it was up %d times"),
		bEnabled ? TEXT("on") : TEXT("off"), PhaseWords[static_cast<int32>(Phase)], bMessagesOff ? TEXT("off") : TEXT("left as they are"), GAreScreenMessagesEnabled ? 1 : 0,
		bFarMoves ? TEXT("covered") : TEXT("not covered (a test's teleports)"), Lines.Num(), StillRows.Num(), NumStillsFound(), Covers.Num());
	for (int32 Index = 0; Index < Covers.Num(); ++Index)
	{
		const FBSLoadingCover& Was = Covers[Index];
		UE_LOG(LogBrokenSky, Display, TEXT("BSLoadingState: %d. '%s': up %.1f s, whole %.1f s; %s; the still %s; '%s: %s'"), Index + 1, *Was.Reason, Was.UpSeconds, Was.WholeSeconds,
			!Was.bGone ? TEXT("still up") : Was.bShownOnly ? TEXT("only shown") : Was.bLiftedReady ? *FString::Printf(TEXT("lifted when the world was ready (%.1f s after it was whole)"), Was.ReadyAfter)
			: *FString::Printf(TEXT("lifted after the longest wait, NOT ready: %s"), *Was.NotReady), *Was.Still, *Was.Label, *Was.Line);
	}
}
