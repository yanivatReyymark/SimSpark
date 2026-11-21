#pragma once

#include "CoreMinimal.h"

class FSocket;

/**
 * Minimal WebSocket server (RFC 6455) on a non-blocking TCP socket.
 *
 * Polled from the game thread (no worker threads), so message handlers can touch the
 * world directly. Text frames only; ping is answered, binary frames are ignored.
 * A plain HTTP GET (no WebSocket upgrade) gets a short text reply, handy to check the
 * port from a browser.
 */
class FScenarioWebSocketServer
{
public:
	struct FMessage
	{
		int32 ClientId = 0;
		FString Text;
	};

	~FScenarioWebSocketServer();

	/** Listens on all interfaces. False if the port cannot be opened. */
	bool Start(int32 Port);
	void Stop();
	bool IsRunning() const { return Listener != nullptr; }
	int32 GetPort() const { return ListenPort; }

	/**
	 * Accepts connections, reads, completes handshakes and decodes frames.
	 * OutOpened / OutClosed list WebSocket clients that connected / went away since the last poll.
	 */
	void Poll(TArray<FMessage>& OutMessages, TArray<int32>& OutOpened, TArray<int32>& OutClosed);

	/** Queues a text message (sent as soon as the socket accepts it). */
	void Send(int32 ClientId, const FString& Text);

	/** Sends a close frame and drops the client once it is flushed. */
	void Close(int32 ClientId);

	int32 NumClients() const;
	FString GetClientAddress(int32 ClientId) const;

private:
	struct FClient
	{
		FSocket* Socket = nullptr;
		FString Address;
		TArray<uint8> In;
		TArray<uint8> Out;
		TArray<uint8> Fragment;
		bool bFragmentIsText = false;
		bool bUpgraded = false;
		bool bClosing = false;
		bool bDead = false;
	};

	/** True when the client has just been upgraded to WebSocket. */
	bool HandleHandshake(FClient& Client);
	void DecodeFrames(int32 ClientId, FClient& Client, TArray<FMessage>& OutMessages);
	void QueueFrame(FClient& Client, uint8 Opcode, const uint8* Data, int32 Length);
	void Flush(FClient& Client);
	void DestroyClient(FClient& Client);

	FSocket* Listener = nullptr;
	int32 ListenPort = 0;
	int32 NextClientId = 1;
	TMap<int32, FClient> Clients;
};
