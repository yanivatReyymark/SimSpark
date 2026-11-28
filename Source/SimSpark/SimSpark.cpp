// Copyright Epic Games, Inc. All Rights Reserved.

#include "SimSpark.h"
#include "Modules/ModuleManager.h"
#include "Containers/Ticker.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "IPixelStreaming2Module.h"
#include "IPixelStreaming2Streamer.h"
#include "IPixelStreaming2InputHandler.h"
#include "Widgets/SViewport.h"
#include "Widgets/SWindow.h"
#if WITH_EDITOR
#include "IPixelStreaming2EditorModule.h"
#include "PixelStreaming2SettingsEnums.h"
#endif

// Step 3.7: stream the Play picture to the web (Pixel Streaming 2) without touching its menu.
// When Play starts, Pixel Streaming tries to stream the play window before it exists ("Failed to get
// PIE viewport"), and a streamer started by hand afterwards shows the picture but drops the browser's
// mouse and keys. What works in the editor is streaming the level editor viewport, which is where
// Play runs, input included. So once Play has a viewport this module starts:
//   - in the editor: Pixel Streaming's level editor viewport stream (as Pixel Streaming >
//     Stream Level Editor), stopped again when Play ends;
//   - in a packaged game: the default streamer, aimed at the game window.
// -SimSparkNoAutoStream turns it off.
class FSimSparkModule : public FDefaultGameModuleImpl
{
public:
	virtual void StartupModule() override
	{
		if (FParse::Param(FCommandLine::Get(), TEXT("SimSparkNoAutoStream")))
			return;
		TickHandle = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateRaw(this, &FSimSparkModule::Tick), 1.0f);
	}

	virtual void ShutdownModule() override
	{
		if (TickHandle.IsValid())
			FTSTicker::GetCoreTicker().RemoveTicker(TickHandle);
	}

private:
	bool Tick(float)
	{
		if (!GEngine)
			return true;

		UWorld* Play = nullptr;
		UGameViewportClient* PlayViewport = nullptr;
		bool bInEditor = false;
		for (const FWorldContext& Context : GEngine->GetWorldContexts())
		{
			if ((Context.WorldType == EWorldType::PIE || Context.WorldType == EWorldType::Game) && Context.World() && Context.GameViewport)
			{
				Play = Context.World();
				PlayViewport = Context.GameViewport;
				bInEditor = Context.WorldType == EWorldType::PIE;
				break;
			}
		}

		if (!Play)
		{
			if (bStartedForPlay)
				Stop();
			HandledWorld.Reset();
			return true;
		}
		if (HandledWorld.Get() == Play)
		{
			// Pixel Streaming may also start its own play-window streamer, which shows the picture but
			// takes no input. Two streamers leave the web player waiting for a choice, so keep only ours.
			if (bStartedEditorStream)
				StopDefaultStreamer();
			return true;
		}
		if (Play->GetRealTimeSeconds() < 1.0)
			return true; // the play window is still settling
		if (!FModuleManager::Get().IsModuleLoaded(TEXT("PixelStreaming2")) || !IPixelStreaming2Module::Get().IsReady())
			return true;

		HandledWorld = Play;
#if !WITH_EDITOR
		(void)bInEditor;
#endif
#if WITH_EDITOR
		if (bInEditor)
		{
			UE_LOG(LogTemp, Log, TEXT("SimSpark: streaming the level editor viewport (Play) with Pixel Streaming"));
			StopDefaultStreamer();
			IPixelStreaming2EditorModule::Get().StartStreaming(EPixelStreaming2EditorStreamTypes::LevelEditorViewport);
			bStartedForPlay = true;
			bStartedEditorStream = true;
			return true;
		}
#endif
		IPixelStreaming2Module& PixelStreaming = IPixelStreaming2Module::Get();
		TSharedPtr<IPixelStreaming2Streamer> Streamer = PixelStreaming.FindStreamer(PixelStreaming.GetDefaultStreamerID());
		if (!Streamer.IsValid())
			return true;
		if (TSharedPtr<IPixelStreaming2InputHandler> Input = Streamer->GetInputHandler().Pin())
		{
			if (TSharedPtr<SViewport> Widget = PlayViewport->GetGameViewportWidget())
				Input->SetTargetViewport(Widget);
			if (TSharedPtr<SWindow> Window = PlayViewport->GetWindow())
				Input->SetTargetWindow(Window);
		}
		if (!Streamer->IsConnected())
		{
			UE_LOG(LogTemp, Log, TEXT("SimSpark: starting Pixel Streaming for the game window"));
			Streamer->StartStreaming();
			bStartedForPlay = true;
		}
		return true;
	}

	void StopDefaultStreamer()
	{
		IPixelStreaming2Module& PixelStreaming = IPixelStreaming2Module::Get();
		TSharedPtr<IPixelStreaming2Streamer> Streamer = PixelStreaming.FindStreamer(PixelStreaming.GetDefaultStreamerID());
		if (Streamer.IsValid() && Streamer->IsConnected())
		{
			UE_LOG(LogTemp, Log, TEXT("SimSpark: stopping the default Pixel Streaming streamer (the editor viewport stream carries Play)"));
			Streamer->StopStreaming();
		}
	}

	// Play ended: stop the stream started for it, so the next Play starts a fresh one
	void Stop()
	{
#if WITH_EDITOR
		if (bStartedEditorStream && FModuleManager::Get().IsModuleLoaded(TEXT("PixelStreaming2Editor")))
			IPixelStreaming2EditorModule::Get().StopStreaming();
#endif
		if (!bStartedEditorStream && FModuleManager::Get().IsModuleLoaded(TEXT("PixelStreaming2")))
		{
			IPixelStreaming2Module& PixelStreaming = IPixelStreaming2Module::Get();
			TSharedPtr<IPixelStreaming2Streamer> Streamer = PixelStreaming.FindStreamer(PixelStreaming.GetDefaultStreamerID());
			if (Streamer.IsValid())
				Streamer->StopStreaming();
		}
		bStartedForPlay = false;
		bStartedEditorStream = false;
	}

	FTSTicker::FDelegateHandle TickHandle;
	TWeakObjectPtr<UWorld> HandledWorld;
	bool bStartedForPlay = false;
	bool bStartedEditorStream = false;
};

IMPLEMENT_PRIMARY_GAME_MODULE(FSimSparkModule, SimSpark, "SimSpark");
