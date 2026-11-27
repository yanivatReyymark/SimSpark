// Copyright Epic Games, Inc. All Rights Reserved.

#include "SimSpark.h"
#include "Modules/ModuleManager.h"
#include "Containers/Ticker.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "IPixelStreaming2Module.h"
#include "IPixelStreaming2Streamer.h"
#include "IPixelStreaming2InputHandler.h"
#include "Engine/GameViewportClient.h"
#include "Widgets/SViewport.h"
#include "Widgets/SWindow.h"

// Step 3.7: when Play starts, Pixel Streaming 2 tries to stream the game window before the window
// exists ("Failed to get PIE viewport"), and the web gets an empty streamer list. This module waits
// until the play world has a viewport and then starts the default streamer, once per Play session,
// exactly as Pixel Streaming > Start Streaming does. -SimSparkNoAutoStream turns it off.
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
		for (const FWorldContext& Context : GEngine->GetWorldContexts())
		{
			if ((Context.WorldType == EWorldType::PIE || Context.WorldType == EWorldType::Game) && Context.World() && Context.GameViewport)
			{
				Play = Context.World();
				PlayViewport = Context.GameViewport;
				break;
			}
		}
		if (!Play)
		{
			// Play ended: stop the stream started for it, so the next Play starts a fresh one
			if (bStartedForPlay && FModuleManager::Get().IsModuleLoaded(TEXT("PixelStreaming2")))
			{
				IPixelStreaming2Module& PixelStreaming = IPixelStreaming2Module::Get();
				TSharedPtr<IPixelStreaming2Streamer> Streamer = PixelStreaming.FindStreamer(PixelStreaming.GetDefaultStreamerID());
				if (Streamer.IsValid())
					Streamer->StopStreaming();
			}
			bStartedForPlay = false;
			HandledWorld.Reset();
			return true;
		}
		if (HandledWorld.Get() == Play || Play->GetRealTimeSeconds() < 1.0)
			return true; // this Play session is done, or its window is still settling

		if (!FModuleManager::Get().IsModuleLoaded(TEXT("PixelStreaming2")))
			return true;
		IPixelStreaming2Module& PixelStreaming = IPixelStreaming2Module::Get();
		if (!PixelStreaming.IsReady())
			return true;

		HandledWorld = Play;
		TSharedPtr<IPixelStreaming2Streamer> Streamer = PixelStreaming.FindStreamer(PixelStreaming.GetDefaultStreamerID());
		if (!Streamer.IsValid())
			return true;

		// Input from the browser goes to the play window: without a target the streamer started
		// this way shows the picture but drops the mouse and keys.
		if (TSharedPtr<IPixelStreaming2InputHandler> Input = Streamer->GetInputHandler().Pin())
		{
			if (TSharedPtr<SViewport> Widget = PlayViewport->GetGameViewportWidget())
				Input->SetTargetViewport(Widget);
			if (TSharedPtr<SWindow> Window = PlayViewport->GetWindow())
				Input->SetTargetWindow(Window);
		}

		if (!Streamer->IsConnected())
		{
			UE_LOG(LogTemp, Log, TEXT("SimSpark: starting Pixel Streaming for the play window"));
			Streamer->StartStreaming();
			bStartedForPlay = true;
		}
		return true;
	}

	FTSTicker::FDelegateHandle TickHandle;
	TWeakObjectPtr<UWorld> HandledWorld;
	bool bStartedForPlay = false;
};

IMPLEMENT_PRIMARY_GAME_MODULE(FSimSparkModule, SimSpark, "SimSpark");
