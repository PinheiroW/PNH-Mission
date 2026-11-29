// EDZ_Quests - map-mod marker providers. Each block only compiles when that mod is loaded (its CfgPatches name becomes
// a preprocessor define), so the mod stays dependency-free. Markers are personal: created on the client from the quest
// state the server sends, replaced on every change, removed when nothing is active.

#ifdef EXPANSIONMODNAVIGATION
// the shields themselves are registered as Expansion icons in 3_Game/EDZ_QuestCompatIcons.c
// DayZ Expansion map: personal (client-only, non-persistent) markers through ExpansionMarkerModule
class EDZ_QExpansionMarkers extends EDZ_QMarkerProvider
{
	ref TStringArray m_UIDs = new TStringArray;

	override void OnState(EDZ_QStateData state)
	{
		ExpansionMarkerModule module = ExpansionMarkerModule.Cast(CF_ModuleCoreManager.Get(ExpansionMarkerModule));
		if (!module)
			return;
		foreach (string old : m_UIDs)
			module.RemovePersonalMarkerByUID(old);
		m_UIDs.Clear();
		if (!state || !state.MapMarkers)
			return;
		int n = 0;
		// quest givers: new quest / hand-in due / plain
		foreach (EDZ_QNpcMark nm : state.Npcs)
		{
			n++;
			string icon = "mk_npc_map";
			if (nm.Kind == "available")
				icon = "mk_quest_available";
			else if (nm.Kind == "turnin")
				icon = "mk_quest_turnin";
			string nuid = "EDZQN_" + n.ToString();
			ExpansionMarkerData nd = ExpansionMarkerData.Create(ExpansionMapMarkerType.PERSONAL, nuid, false);
			nd.SetName(nm.Name);
			nd.SetIcon(EDZ_QIcons.MapName(icon));
			nd.SetPosition(nm.Pos);
			nd.SetColor(ARGB(255, 255, 255, 255));
			nd.SetVisibility(EXPANSION_MARKER_VIS_MAP);
			nd.SetLockState(true);
			if (module.CreateMarker(nd))
				m_UIDs.Insert(nuid);
		}
		foreach (EDZ_QStateQuest q : state.Quests)
		{
			bool tracked = (q.ID == state.Tracked);
			foreach (EDZ_QObjectiveInfo o : q.Objectives)
			{
				if (!o.HasPos || o.Done || !o.Active)
					continue;
				n++;
				string uid = "EDZQ_" + q.ID + "_" + n.ToString();
				ExpansionMarkerData data = ExpansionMarkerData.Create(ExpansionMapMarkerType.PERSONAL, uid, false);
				data.SetName(EDZ_QUtil.Short(q.Name, 24) + ": " + EDZ_QUtil.Short(o.Text, 28));
				data.SetIcon(EDZ_QIcons.MapName(EDZ_QIcons.Objective(o)));
				data.SetPosition(o.Pos);
				data.SetColor(ARGB(255, 255, 255, 255));
				if (tracked)
					data.SetVisibility(EXPANSION_MARKER_VIS_WORLD | EXPANSION_MARKER_VIS_MAP);
				else
					data.SetVisibility(EXPANSION_MARKER_VIS_MAP);
				data.SetLockState(true);
				if (module.CreateMarker(data))
					m_UIDs.Insert(uid);
			}
		}
	}
}

modded class MissionGameplay
{
	override void OnInit()
	{
		super.OnInit();
		EDZ_QuestClient.RegisterProvider(new EDZ_QExpansionMarkers());
	}
}
#endif

#ifdef LBmaster_Groups
// LBmaster Advanced Groups map: temp markers created on the client are local to that client (per the LBmaster scripting
// docs: changes made client side only affect that client). Written against the documented API, not yet compiled
// against the mod - report any error line and it will be fixed.
class EDZ_QLBMarkers extends EDZ_QMarkerProvider
{
	ref array<int> m_UIDs = new array<int>;

	override void OnState(EDZ_QStateData state)
	{
		foreach (int old : m_UIDs)
			LBStaticMarkerManager.Get.RemoveServerMarker(old);
		m_UIDs.Clear();
		if (!state || !state.MapMarkers)
			return;
		foreach (EDZ_QStateQuest q : state.Quests)
		{
			bool tracked = (q.ID == state.Tracked);
			foreach (EDZ_QObjectiveInfo o : q.Objectives)
			{
				if (!o.HasPos || o.Done || !o.Active)
					continue;
				int color = ARGB(255, 200, 200, 200);
				if (tracked)
					color = ARGB(255, 255, 200, 0);
				LBServerMarker m = LBStaticMarkerManager.Get.AddTempServerMarker(EDZ_QUtil.Short(q.Name, 24) + ": " + EDZ_QUtil.Short(o.Text, 28), o.Pos, "waypoint", color, true, tracked, true, true);
				if (m)
					m_UIDs.Insert(m.uid);
			}
		}
	}
}

modded class MissionGameplay
{
	override void OnInit()
	{
		super.OnInit();
		EDZ_QuestClient.RegisterProvider(new EDZ_QLBMarkers());
	}
}
#endif
