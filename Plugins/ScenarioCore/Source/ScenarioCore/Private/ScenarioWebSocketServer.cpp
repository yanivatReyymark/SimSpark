#include "ScenarioWebSocketServer.h"

#include "IPAddress.h"
#include "Misc/Base64.h"
#include "Misc/SecureHash.h"
#include "Sockets.h"
#include "SocketSubsystem.h"

namespace
{
	constexpr int32 ScenarioWs_MaxMessage = 4 * 1024 * 1024;
	constexpr int32 ScenarioWs_MaxHandshake = 16 * 1024;
	constexpr int32 ScenarioWs_MaxPending = 16 * 1024 * 1024;
	const TCHAR* ScenarioWs_Guid = TEXT("258EAFA5-E914-47DA-95CA-C5AB0DC85B11");

	ISocketSubsystem* ScenarioWs_Sockets()
	{
		return ISocketSubsystem::Get(PLATFORM_SOCKETSUBSYSTEM);
	}

	FString ScenarioWs_Utf8ToString(const uint8* Data, int32 Length)
	{
		const FUTF8ToTCHAR Converted(reinterpret_cast<const ANSICHAR*>(Data), Length);
		return FString(Converted.Length(), Converted.Get());
	}

	void ScenarioWs_AppendUtf8(TArray<uint8>& Out, const FString& Text)
	{
		const FTCHARToUTF8 Utf8(*Text);
		Out.Append(reinterpret_cast<const uint8*>(Utf8.Get()), Utf8.Length());
	}
}

FScenarioWebSocketServer::~FScenarioWebSocketServer()
{
	Stop();
}

bool FScenarioWebSocketServer::Start(int32 Port)
{
	Stop();

	ISocketSubsystem* Sockets = ScenarioWs_Sockets();
	if (!Sockets)
		return false;

	FSocket* Socket = Sockets->CreateSocket(NAME_Stream, TEXT("ScenarioApi listener"), false);
	if (!Socket)
		return false;

	const TSharedRef<FInternetAddr> Address = Sockets->CreateInternetAddr();
	Address->SetAnyAddress();
	Address->SetPort(Port);
	Socket->SetNonBlocking(true);
	if (!Socket->Bind(*Address) || !Socket->Listen(16))
	{
		Sockets->DestroySocket(Socket);
		return false;
	}

	Listener = Socket;
	ListenPort = Port;
	return true;
}

void FScenarioWebSocketServer::Stop()
{
	for (TPair<int32, FClient>& Pair : Clients)
		DestroyClient(Pair.Value);
	Clients.Empty();

	if (Listener)
	{
		Listener->Close();
		if (ISocketSubsystem* Sockets = ScenarioWs_Sockets())
			Sockets->DestroySocket(Listener);
		Listener = nullptr;
	}
	ListenPort = 0;
}

int32 FScenarioWebSocketServer::NumClients() const
{
	int32 Count = 0;
	for (const TPair<int32, FClient>& Pair : Clients)
	{
		if (Pair.Value.bUpgraded && !Pair.Value.bDead)
			++Count;
	}
	return Count;
}

FString FScenarioWebSocketServer::GetClientAddress(int32 ClientId) const
{
	const FClient* Client = Clients.Find(ClientId);
	return Client ? Client->Address : FString();
}

void FScenarioWebSocketServer::Poll(TArray<FMessage>& OutMessages, TArray<int32>& OutOpened, TArray<int32>& OutClosed)
{
	if (!Listener)
		return;

	ISocketSubsystem* Sockets = ScenarioWs_Sockets();

	// new connections
	bool bPending = false;
	while (Listener->HasPendingConnection(bPending) && bPending)
	{
		FSocket* Socket = Listener->Accept(TEXT("ScenarioApi client"));
		if (!Socket)
			break;

		Socket->SetNonBlocking(true);
		Socket->SetNoDelay(true);

		FClient Client;
		Client.Socket = Socket;
		const TSharedRef<FInternetAddr> Peer = Sockets->CreateInternetAddr();
		if (Socket->GetPeerAddress(*Peer))
			Client.Address = Peer->ToString(/*bAppendPort=*/true);
		Clients.Add(NextClientId++, MoveTemp(Client));
	}

	TArray<int32> Gone;
	for (TPair<int32, FClient>& Pair : Clients)
	{
		FClient& Client = Pair.Value;

		// read everything available
		uint32 PendingSize = 0;
		bool bReadSomething = false;
		while (!Client.bDead && Client.Socket->HasPendingData(PendingSize) && PendingSize > 0)
		{
			const int32 Start = Client.In.Num();
			const int32 Chunk = static_cast<int32>(FMath::Min<uint32>(PendingSize, 65536u));
			Client.In.AddUninitialized(Chunk);
			int32 Read = 0;
			if (!Client.Socket->Recv(Client.In.GetData() + Start, Chunk, Read))
			{
				Client.In.SetNum(Start);
				Client.bDead = true;
				break;
			}
			Client.In.SetNum(Start + Read);
			if (Read <= 0)
				break;
			bReadSomething = true;
			if (Client.In.Num() > ScenarioWs_MaxMessage + 16)
				Client.bDead = true;
		}

		// readable with nothing to read = the peer closed the connection
		if (!Client.bDead && !bReadSomething
			&& Client.Socket->Wait(ESocketWaitConditions::WaitForRead, FTimespan::Zero())
			&& !(Client.Socket->HasPendingData(PendingSize) && PendingSize > 0))
		{
			Client.bDead = true;
		}

		if (!Client.bDead && !Client.bUpgraded && Client.In.Num() > 0 && HandleHandshake(Client))
			OutOpened.Add(Pair.Key);

		if (!Client.bDead && Client.bUpgraded)
			DecodeFrames(Pair.Key, Client, OutMessages);

		if (!Client.bDead)
			Flush(Client);

		if (Client.bDead)
			Gone.Add(Pair.Key);
	}

	for (const int32 Id : Gone)
	{
		if (FClient* Client = Clients.Find(Id))
		{
			if (Client->bUpgraded)
				OutClosed.Add(Id);
			DestroyClient(*Client);
			Clients.Remove(Id);
		}
	}
}

bool FScenarioWebSocketServer::HandleHandshake(FClient& Client)
{
	// wait for the end of the HTTP request headers
	int32 End = INDEX_NONE;
	const TArray<uint8>& In = Client.In;
	for (int32 Index = 3; Index < In.Num(); ++Index)
	{
		if (In[Index - 3] == '\r' && In[Index - 2] == '\n' && In[Index - 1] == '\r' && In[Index] == '\n')
		{
			End = Index + 1;
			break;
		}
	}
	if (End == INDEX_NONE)
	{
		if (In.Num() > ScenarioWs_MaxHandshake)
			Client.bDead = true;
		return false;
	}

	const FString Request = ScenarioWs_Utf8ToString(In.GetData(), End);
	Client.In.RemoveAt(0, End);

	TArray<FString> Lines;
	Request.ParseIntoArrayLines(Lines);
	FString Key;
	for (const FString& Line : Lines)
	{
		static const FString KeyHeader(TEXT("Sec-WebSocket-Key:"));
		if (Line.StartsWith(KeyHeader, ESearchCase::IgnoreCase))
			Key = Line.Mid(KeyHeader.Len()).TrimStartAndEnd();
	}

	if (Key.IsEmpty())
	{
		// plain HTTP: say what this port is, then close
		const FString BodyText = TEXT("SimSpark Scenario API - connect with a WebSocket client (see Docs/ScenarioAPI.md)\n");
		const FTCHARToUTF8 BodyUtf8(*BodyText);
		ScenarioWs_AppendUtf8(Client.Out, FString::Printf(
			TEXT("HTTP/1.1 200 OK\r\nContent-Type: text/plain; charset=utf-8\r\nContent-Length: %d\r\nConnection: close\r\n\r\n%s"),
			BodyUtf8.Length(), *BodyText));
		Client.bClosing = true;
		return false;
	}

	const FTCHARToUTF8 KeyUtf8(*(Key + ScenarioWs_Guid));
	uint8 Hash[20];
	FSHA1::HashBuffer(KeyUtf8.Get(), KeyUtf8.Length(), Hash);
	const FString Accept = FBase64::Encode(Hash, 20);

	ScenarioWs_AppendUtf8(Client.Out, FString::Printf(
		TEXT("HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Accept: %s\r\n\r\n"), *Accept));
	Client.bUpgraded = true;
	return true;
}

void FScenarioWebSocketServer::DecodeFrames(int32 ClientId, FClient& Client, TArray<FMessage>& OutMessages)
{
	TArray<uint8>& In = Client.In;
	int32 Pos = 0;

	while (!Client.bDead)
	{
		const int32 Available = In.Num() - Pos;
		if (Available < 2)
			break;

		const uint8 B0 = In[Pos];
		const uint8 B1 = In[Pos + 1];
		const bool bFinal = (B0 & 0x80) != 0;
		const uint8 Opcode = B0 & 0x0F;
		const bool bMasked = (B1 & 0x80) != 0;

		uint64 Length = B1 & 0x7F;
		int32 HeaderSize = 2;
		if (Length == 126)
		{
			if (Available < 4)
				break;
			Length = (static_cast<uint64>(In[Pos + 2]) << 8) | In[Pos + 3];
			HeaderSize = 4;
		}
		else if (Length == 127)
		{
			if (Available < 10)
				break;
			Length = 0;
			for (int32 Byte = 0; Byte < 8; ++Byte)
				Length = (Length << 8) | In[Pos + 2 + Byte];
			HeaderSize = 10;
		}

		if (Length > static_cast<uint64>(ScenarioWs_MaxMessage))
		{
			Client.bDead = true;
			break;
		}

		const int32 MaskSize = bMasked ? 4 : 0;
		const int32 PayloadSize = static_cast<int32>(Length);
		if (Available < HeaderSize + MaskSize + PayloadSize)
			break;

		uint8* Payload = In.GetData() + Pos + HeaderSize + MaskSize;
		if (bMasked)
		{
			const uint8* Mask = In.GetData() + Pos + HeaderSize;
			for (int32 Index = 0; Index < PayloadSize; ++Index)
				Payload[Index] ^= Mask[Index & 3];
		}

		switch (Opcode)
		{
		case 0x1: // text
		case 0x2: // binary
			Client.Fragment.Reset();
			Client.bFragmentIsText = (Opcode == 0x1);
			[[fallthrough]]; // the first fragment carries data too
		case 0x0: // continuation
			Client.Fragment.Append(Payload, PayloadSize);
			if (Client.Fragment.Num() > ScenarioWs_MaxMessage)
			{
				Client.bDead = true;
				break;
			}
			if (bFinal)
			{
				if (Client.bFragmentIsText)
				{
					FMessage Message;
					Message.ClientId = ClientId;
					Message.Text = ScenarioWs_Utf8ToString(Client.Fragment.GetData(), Client.Fragment.Num());
					OutMessages.Add(MoveTemp(Message));
				}
				Client.Fragment.Reset();
			}
			break;

		case 0x8: // close: echo the status code, then drop
			QueueFrame(Client, 0x8, Payload, FMath::Min(PayloadSize, 2));
			Client.bClosing = true;
			break;

		case 0x9: // ping
			QueueFrame(Client, 0xA, Payload, PayloadSize);
			break;

		default: // pong / reserved
			break;
		}

		Pos += HeaderSize + MaskSize + PayloadSize;
	}

	if (Pos > 0)
		In.RemoveAt(0, FMath::Min(Pos, In.Num()));
}

void FScenarioWebSocketServer::QueueFrame(FClient& Client, uint8 Opcode, const uint8* Data, int32 Length)
{
	TArray<uint8>& Out = Client.Out;
	Out.Add(static_cast<uint8>(0x80 | Opcode));
	if (Length < 126)
	{
		Out.Add(static_cast<uint8>(Length));
	}
	else if (Length <= 0xFFFF)
	{
		Out.Add(126);
		Out.Add(static_cast<uint8>((Length >> 8) & 0xFF));
		Out.Add(static_cast<uint8>(Length & 0xFF));
	}
	else
	{
		Out.Add(127);
		const uint64 Length64 = static_cast<uint64>(Length);
		for (int32 Byte = 7; Byte >= 0; --Byte)
			Out.Add(static_cast<uint8>((Length64 >> (8 * Byte)) & 0xFF));
	}
	if (Length > 0)
		Out.Append(Data, Length);
}

void FScenarioWebSocketServer::Flush(FClient& Client)
{
	if (Client.Out.Num() > 0)
	{
		int32 Sent = 0;
		if (!Client.Socket->Send(Client.Out.GetData(), Client.Out.Num(), Sent))
		{
			ISocketSubsystem* Sockets = ScenarioWs_Sockets();
			if (!Sockets || Sockets->GetLastErrorCode() != SE_EWOULDBLOCK)
			{
				Client.bDead = true;
				return;
			}
			Sent = 0;
		}
		if (Sent > 0)
			Client.Out.RemoveAt(0, Sent);
		if (Client.Out.Num() > ScenarioWs_MaxPending)
			Client.bDead = true; // client stopped reading
	}

	if (Client.bClosing && Client.Out.Num() == 0)
		Client.bDead = true;
}

void FScenarioWebSocketServer::Send(int32 ClientId, const FString& Text)
{
	FClient* Client = Clients.Find(ClientId);
	if (!Client || !Client->bUpgraded || Client->bClosing || Client->bDead)
		return;

	const FTCHARToUTF8 Utf8(*Text);
	QueueFrame(*Client, 0x1, reinterpret_cast<const uint8*>(Utf8.Get()), Utf8.Length());
	Flush(*Client);
}

void FScenarioWebSocketServer::Close(int32 ClientId)
{
	FClient* Client = Clients.Find(ClientId);
	if (!Client || Client->bDead)
		return;

	const uint8 NormalClosure[2] = { 0x03, 0xE8 }; // 1000
	if (Client->bUpgraded)
		QueueFrame(*Client, 0x8, NormalClosure, 2);
	Client->bClosing = true;
	Flush(*Client);
}

void FScenarioWebSocketServer::DestroyClient(FClient& Client)
{
	if (Client.Socket)
	{
		Client.Socket->Close();
		if (ISocketSubsystem* Sockets = ScenarioWs_Sockets())
			Sockets->DestroySocket(Client.Socket);
		Client.Socket = nullptr;
	}
}
