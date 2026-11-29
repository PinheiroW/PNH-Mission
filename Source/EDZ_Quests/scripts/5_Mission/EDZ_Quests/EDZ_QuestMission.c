// EDZ_Quests - mission hooks: server start/stop and connect/disconnect, the client frame update, vanilla map marks.

modded class MissionServer
{
	override void OnInit()
	{
		super.OnInit();
		EDZ_QuestServer.Get().OnServerStart();
	}

	override void OnMissionFinish()
	{
		EDZ_QuestServer.Get().OnServerStop();
		super.OnMissionFinish();
	}

	override void InvokeOnConnect(PlayerBase player, PlayerIdentity identity)
	{
		super.InvokeOnConnect(player, identity);
		EDZ_QuestServer.Get().OnPlayerConnect(player, identity);
	}

	override void InvokeOnDisconnect(PlayerBase player)
	{
		EDZ_QuestServer.Get().OnPlayerDisconnect(player);
		super.InvokeOnDisconnect(player);
	}
}

modded class MissionGameplay
{
	override void OnInit()
	{
		super.OnInit();
		EDZ_QuestClient.Get();   // binds EDZ_QuestClientAPI before any RPC or NPC name lookup
	}

	override void OnUpdate(float timeslice)
	{
		super.OnUpdate(timeslice);
		EDZ_QuestClient.Get().OnUpdate(timeslice);
	}

	override void OnMissionFinish()
	{
		EDZ_QuestClient.Get().OnMissionEnd();
		super.OnMissionFinish();
	}
}

// vanilla in-game map. Mods that replace the map menu get their marks through EDZ_QMarkerProvider (compat add-ons).
modded class MapMenu
{
	override void OnShow()
	{
		super.OnShow();
		EDZ_QuestClient.Get().AddMapMarks(m_MapWidgetInstance);
	}
}
