// EDZ_Quests - client side: RPC receive, menu lifetime, journal key, HUD tracker + marker, voice lines, map marks.
// Map-mod compatibility hooks in through EDZ_QMarkerProvider (one small add-on per map mod registers a provider).
// Lives in 5_Mission (static-memory budget); 4_World code reaches it through EDZ_QuestClientAPI (EDZ_QuestBridge.c).

class EDZ_QMarkerProvider
{
	// called whenever the active quest state changes; providers push markers into their map mod
	void OnState(EDZ_QStateData state) {}
}

class EDZ_QuestClient extends EDZ_QuestClientAPI
{
	protected static ref EDZ_QuestClient s_Instance;
	protected static ref array<ref EDZ_QMarkerProvider> s_Providers = new array<ref EDZ_QMarkerProvider>;

	ref EDZ_QMenuData m_MenuData;
	ref EDZ_QStateData m_State;
	ref EDZ_QuestMenu m_Menu;
	ref EffectSound m_Voice;
	protected float m_LastAutoRefresh;
	protected bool m_MenuWanted;          // the player asked for the menu (F / J); unsolicited menu payloads are ignored
	protected string m_HudSig;            // what the tracker last drew; the lines are rebuilt only when it changes

	protected Widget m_HudRoot;
	protected TextWidget m_HudTitle;
	protected TextWidget m_PNHKeyHint;
	protected string m_PNHV12MarkerPath;
	protected TextWidget m_PNHClock;
	protected float m_PNHStateAt;
	protected float m_PNHLastCheck = -1;
	protected string m_PNHClockKey;
	protected int m_PNHClockValue = -2;
	protected ref map<string, int> m_PNHWarned = new map<string, int>;
	protected ref map<int, int> m_PNHDistanceSlots = new map<int, int>;
	protected Widget m_HudMarker;
	protected TextWidget m_HudMarkerText;

	static EDZ_QuestClient Get()
	{
		if (!s_Instance)
		{
			s_Instance = new EDZ_QuestClient();
			EDZ_QuestClientAPI.Register(s_Instance);
		}
		return s_Instance;
	}

	static void RegisterProvider(EDZ_QMarkerProvider p)
	{
		if (!p)
			return;
		// MissionGameplay.OnInit runs on every join in one game session: one provider per type
		foreach (EDZ_QMarkerProvider e : s_Providers)
		{
			if (e.Type() == p.Type())
				return;
		}
		s_Providers.Insert(p);
	}

	// end of a mission (disconnect, kick, server change): the workspace survives, so drop everything drawn or cached
	void OnMissionEnd()
	{
		if (m_Menu)
		{
			m_Menu.Close();
			m_Menu = null;
		}
		if (m_HudRoot)
		{
			m_HudRoot.Unlink();
			m_HudRoot = null;
		}
		m_HudLineWidgets = null;
		m_HudSig = "";
		m_State = null;
		m_PNHClock = null;
		m_PNHClockKey = "";
		m_PNHClockValue = -2;
		m_PNHLastCheck = -1;
		m_PNHWarned.Clear();
		m_PNHDistanceSlots.Clear();
		m_MenuData = null;
		m_MenuWanted = false;
		m_ChunkSub = -1;
		m_ChunkParts = null;
		if (m_Voice)
			m_Voice.SoundStop();
	}

	EDZ_QStateData GetState()
	{
		return m_State;
	}

	// configured name of the quest NPC standing at pos (from the state payload), "" when unknown
	override string NpcNameAt(vector pos)
	{
		if (!m_State)
			return "";
		foreach (EDZ_QNpcMark nm : m_State.Npcs)
		{
			if (vector.Distance(nm.Pos, pos) < 3)
				return nm.Name;
		}
		return "";
	}

	// the F prompt of the static object standing at pos, "" when nothing the server placed as a quest giver is there
	override string StaticGiverPrompt(vector pos)
	{
		if (!m_State || !m_State.Spots)
			return "";
		foreach (EDZ_QGiverSpot sp : m_State.Spots)
		{
			if (vector.Distance(sp.Pos, pos) < 1.0)
				return sp.Prompt;
		}
		return "";
	}

	override void OpenMenu(string mode)
	{
		m_MenuWanted = true;
		Send(EDZ_QConst.C2S_OPEN, mode);
		// open at once from the last snapshot when it belongs to the same place (journal, or the same NPC); the fresh
		// payload replaces it when it lands. First open of a session still waits for the server.
		if (!m_MenuData || m_Menu)
			return;
		string near = "";
		if (mode != "journal")
		{
			Object n = NearestNPC(8);
			if (!n)
				return;
			near = NpcNameAt(n.GetPosition());
			if (near == "")
				return;
		}
		if (m_MenuData.NpcName != near && !(mode == "journal" && m_MenuData.NpcID == ""))
			return;
		if (mode != "journal" && m_MenuData.NpcID == "")
			return;
		m_MenuData.Status = "Refreshing...";
		ShowMenu();
	}

	// the card of one quest (description, dialogue, objectives, reward items) is fetched when it is selected
	void RequestCard(string questId)
	{
		Send(EDZ_QConst.C2S_CARD, questId);
	}

	void RequestAchievements()
	{
		Send(EDZ_QConst.C2S_ACH, "");
	}

	void Send(int sub, string s)
	{
		PlayerBase p = PlayerBase.Cast(GetGame().GetPlayer());
		if (!p)
			return;
		GetGame().RPCSingleParam(p, EDZ_QConst.RPC_ID, new Param2<int, string>(sub, s), true);
	}

	// chunk reassembly for long payloads (see EDZ_QuestServer.Send)
	protected int m_ChunkSub = -1;
	protected int m_ChunkTotal;
	protected int m_ChunkGot;
	protected ref array<string> m_ChunkParts;

	override void OnRPC(ParamsReadContext ctx)
	{
		Param2<int, string> p = new Param2<int, string>(0, "");
		if (!ctx.Read(p))
			return;
		if (p.param1 == EDZ_QConst.S2C_CHUNK)
		{
			OnChunk(p.param2);
			return;
		}
		Handle(p.param1, p.param2);
	}

	protected void OnChunk(string packet)
	{
		int a = packet.IndexOf("|");
		if (a < 0)
			return;
		int b = packet.IndexOfFrom(a + 1, "|");
		if (b < 0)
			return;
		int c = packet.IndexOfFrom(b + 1, "|");
		if (c < 0)
			return;
		int sub = packet.Substring(0, a).ToInt();
		int idx = packet.Substring(a + 1, b - a - 1).ToInt();
		int total = packet.Substring(b + 1, c - b - 1).ToInt();
		string part = packet.Substring(c + 1, packet.Length() - c - 1);
		if (m_ChunkSub != sub || m_ChunkTotal != total || !m_ChunkParts)
		{
			m_ChunkSub = sub;
			m_ChunkTotal = total;
			m_ChunkGot = 0;
			m_ChunkParts = new array<string>;
			for (int i = 0; i < total; i++)
				m_ChunkParts.Insert("");
		}
		if (idx < 0 || idx >= total)
			return;
		if (m_ChunkParts[idx] == "")
			m_ChunkGot++;
		m_ChunkParts[idx] = part;
		if (m_ChunkGot < total)
			return;
		string json = "";
		foreach (string s : m_ChunkParts)
			json += s;
		m_ChunkSub = -1;
		m_ChunkParts = null;
		Handle(sub, json);
	}

	protected void Handle(int sub, string json)
	{
		if (sub == EDZ_QConst.S2C_MENU)
		{
			EDZ_QMenuData md = new EDZ_QMenuData;
			bool ok = EDZ_QJson<EDZ_QMenuData>.Load(json, md);
			Print("[EDZ_Quests] client menu data: " + json.Length().ToString() + " chars, parse=" + ok.ToString() + ", quests=" + md.Quests.Count().ToString() + ", npc='" + md.NpcName + "'");
			if (!ok)
				return;
			if (!m_MenuWanted)
				return;   // not asked for (admin command on this player, a reply that arrived after the menu was closed)
			m_MenuData = md;
			m_LastAutoRefresh = GetGame().GetTickTime();   // the server just sent a fresh menu, no need to ask again
			ShowMenu();
		}
		else if (sub == EDZ_QConst.S2C_STATE)
		{
			EDZ_QStateData sd = new EDZ_QStateData;
			if (!EDZ_QJson<EDZ_QStateData>.Load(json, sd))
				return;
			m_State = sd;
			m_PNHStateAt = GetGame().GetTickTime();
			m_PNHLastCheck = -1;
			m_PNHClockValue = -2;
			if (EDZ_QIcons.s_Base != sd.IconPath)
			{
				EDZ_QIcons.s_Base = sd.IconPath;
				EDZ_QChrome.Apply(m_HudRoot);   // the HUD is built before the first state arrives
			}
			UpdateHud();
			foreach (EDZ_QMarkerProvider prov : s_Providers)
				prov.OnState(m_State);
			// an open menu is a snapshot: ask for a fresh one when the state moves (at most once a second)
			if (m_Menu && GetGame().GetTickTime() - m_LastAutoRefresh > 1.0)
			{
				m_LastAutoRefresh = GetGame().GetTickTime();
				Send(EDZ_QConst.C2S_OPEN, "refresh");   // data only: no greeting, voice line or engage replay
			}
		}
		else if (sub == EDZ_QConst.S2C_CARD)
		{
			EDZ_QQuestInfo card = new EDZ_QQuestInfo;
			if (!EDZ_QJson<EDZ_QQuestInfo>.Load(json, card))
				return;
			card.Full = true;
			if (m_MenuData)
			{
				for (int ci = 0; ci < m_MenuData.Quests.Count(); ci++)
				{
					if (m_MenuData.Quests[ci].ID == card.ID)
						m_MenuData.Quests.Set(ci, card);
				}
			}
			if (m_Menu)
				m_Menu.OnCard(card);
		}
		else if (sub == EDZ_QConst.S2C_ACH)
		{
			EDZ_QAchList al = new EDZ_QAchList;
			if (!EDZ_QJson<EDZ_QAchList>.Load(json, al))
				return;
			if (m_MenuData)
			{
				m_MenuData.AchievementInfos = al.AchievementInfos;
				m_MenuData.AchLoaded = true;
			}
			if (m_Menu)
				m_Menu.OnAchievements();
		}
		else if (sub == EDZ_QConst.S2C_MESSAGE)
		{
			if (m_Menu)
				m_Menu.SetStatus(json);
			else
				NotificationSystem.AddNotificationExtended(6, "Missões", json, EDZ_QIcons.Path("mk_quest_active"));
		}
		else if (sub == EDZ_QConst.S2C_VOICE)
		{
			int bar = json.IndexOf("|");
			if (bar > 0)
				PlayVoice(json.Substring(0, bar));
		}
	}

	void ShowMenu()
	{
		if (!m_Menu)
		{
			if (GetGame().GetUIManager().GetMenu())
			{
				m_MenuWanted = false;   // another menu is up (inventory, map, a mod): do not stack on it
				return;
			}
			m_Menu = new EDZ_QuestMenu;
			GetGame().GetUIManager().ShowScriptedMenu(m_Menu, null);
		}
		m_Menu.SetData(m_MenuData);
	}

	void OnMenuClosed(EDZ_QuestMenu menu)
	{
		if (m_Menu == menu)
			m_Menu = null;
		m_MenuWanted = false;
		Send(EDZ_QConst.C2S_CLOSE, "");
	}

	// called every frame by MissionGameplay
	void OnUpdate(float dt)
	{
		if (!m_Menu && !GetGame().GetUIManager().GetMenu())
		{
			if (GetGame().GetInput().LocalPress(EDZ_QConst.INPUT_JOURNAL))
				OpenMenu("journal");
			else if (GetGame().GetInput().LocalPress(EDZ_QConst.INPUT_HUD))
				CycleHudMode();
		}
		UpdateHud();
	}

	// ---------------- voice ----------------

	void PlayVoice(string soundSet)
	{
		if (soundSet == "" || !GetGame().GetPlayer())
			return;
		if (!GetGame().ConfigIsExisting("CfgSoundSets " + soundSet))
		{
			Print("[EDZ_Quests] sound set '" + soundSet + "' does not exist on this client");
			return;
		}
		Object npc = NearestNPC(40);
		if (m_Voice)
			m_Voice.SoundStop();
		if (npc)
			m_Voice = SEffectManager.PlaySoundOnObject(soundSet, npc);
		else
			m_Voice = SEffectManager.PlaySound(soundSet, GetGame().GetPlayer().GetPosition());
		if (m_Voice)
			m_Voice.SetAutodestroy(true);
	}

	Object NearestNPC(float radius)
	{
		vector pos = GetGame().GetPlayer().GetPosition();
		array<Object> objs = new array<Object>;
		array<CargoBase> proxy = new array<CargoBase>;
		GetGame().GetObjectsAtPosition3D(pos, radius, objs, proxy);
		Object best;
		float bestD = radius + 1;
		foreach (Object o : objs)
		{
			if (!o.IsInherited(EDZ_QuestNPC) && !o.IsInherited(EDZ_QuestBoard) && StaticGiverPrompt(o.GetPosition()) == "")
				continue;
			float d = vector.Distance(o.GetPosition(), pos);
			if (d < bestD)
			{
				bestD = d;
				best = o;
			}
		}
		return best;
	}

	// ---------------- HUD ----------------
	// Tracker top right on the HUD panel: four lines at most. Finished objectives collapse into one line, the live ones
	// follow, anything beyond becomes "+N more", and the return-to-NPC line appears once everything is done. The
	// chevron over the next objective shrinks with distance. The HUD key cycles full / marker only / hidden.

	static const int HUD_LINES = 4;
	static const int HUD_MODE_FULL = 0;
	static const int HUD_MODE_MARKER = 1;
	static const int HUD_MODE_OFF = 2;

	protected int m_HudMode = 0;
	protected Widget m_HudTracker;
	protected Widget m_HudLinesPanel;
	protected ImageWidget m_HudMarkerImg;
	protected ref array<Widget> m_HudLineWidgets;
	protected Widget m_HudPanelImg;
	protected float m_HudS = 1.0;   // screen px per layout px (layouts are 1080p reference units, SetPos/SetSize take screen px)

	// a line is one or two rows of text: chars per row at 16 px Book is ~7.5 px a char, so 250 px = 33, 324 px = 43
	static const int HUD_ROW_H = 28;
	static const int HUD_LINE_GAP = 4;
	static const int HUD_TOP = 38;      // hud_lines panel y in the layout
	static const int HUD_BOTTOM = 10;   // panel art below the last line

	protected void CreateHud()
	{
		m_HudRoot = GetGame().GetWorkspace().CreateWidgets("EDZ_Quests/gui/layouts/edz_quests_hud.layout");
		EDZ_QChrome.Apply(m_HudRoot);
		m_HudTracker = m_HudRoot.FindAnyWidget("hud_tracker");
		m_HudTitle = TextWidget.Cast(m_HudRoot.FindAnyWidget("hud_title"));
		m_PNHKeyHint = TextWidget.Cast(m_HudRoot.FindAnyWidget("pnh_key_hint"));
		m_PNHClock = TextWidget.Cast(m_HudRoot.FindAnyWidget("pnh_hud_clock"));
		m_HudLinesPanel = m_HudRoot.FindAnyWidget("hud_lines");
		m_HudMarker = m_HudRoot.FindAnyWidget("hud_marker");
		m_HudMarkerText = TextWidget.Cast(m_HudRoot.FindAnyWidget("hud_marker_text"));
		m_HudMarkerImg = ImageWidget.Cast(m_HudRoot.FindAnyWidget("hud_marker_img"));
		m_PNHV12MarkerPath = "";
		m_HudPanelImg = m_HudRoot.FindAnyWidget("hud_panel_img");
		float pw, ph;
		m_HudLinesPanel.GetSize(pw, ph);
		if (pw > 50)
			m_HudS = pw / 436.0;
		m_HudLineWidgets = new array<Widget>;
		for (int i = 0; i < HUD_LINES; i++)
		{
			Widget line = GetGame().GetWorkspace().CreateWidgets("EDZ_Quests/gui/layouts/edz_quests_hudline.layout", m_HudLinesPanel);
			line.SetPos(0, i * 26 * m_HudS);
			line.Show(false);
			m_HudLineWidgets.Insert(line);
		}
	}

	void CycleHudMode()
	{
		m_HudMode++;
		if (m_HudMode > HUD_MODE_OFF)
			m_HudMode = HUD_MODE_FULL;
		string what = "HUD de missões ativado";
		if (m_HudMode == HUD_MODE_MARKER)
			what = "HUD de missões: apenas marcador";
		else if (m_HudMode == HUD_MODE_OFF)
			what = "HUD de missões oculto";
		NotificationSystem.AddNotificationExtended(3, "Missões", what, EDZ_QIcons.Path("mk_quest_active"));
		UpdateHud();
	}

	// the objective the chevron points at: the first active one with a position in the tracked quest
	EDZ_QObjectiveInfo MarkerObjective(EDZ_QStateQuest q)
	{
		if (!q)
			return null;
		foreach (EDZ_QObjectiveInfo o : q.Objectives)
		{
			if (o.Active && o.HasPos && !o.Done)
				return o;
		}
		return null;
	}

	// one tracker line at layout y; a long text wraps onto a second row inside a clipping box, anything past two rows is
	// cut with "...". Returns the height used in layout px.
	protected int HudLine(int slot, int y, string icon, string text, string count, bool dim)
	{
		if (slot < 0 || slot >= m_HudLineWidgets.Count())
			return 0;
		Widget line = m_HudLineWidgets[slot];
		line.Show(true);
		line.SetPos(0, y * m_HudS);
		EDZ_QIcons.Set(ImageWidget.Cast(line.FindAnyWidget("hl_icon")), icon);
		Widget clip = line.FindAnyWidget("hl_clip");
		MultilineTextWidget t = MultilineTextWidget.Cast(line.FindAnyWidget("hl_text"));
		// the text may use the count column when there is no count
		int availPx = 288;
		int perRow = 22;
		if (count == "")
		{
			availPx = 404;
			perRow = 32;
		}
		int rows = 1;
		if (text.Length() > perRow)
			rows = 2;
		if (text.Length() > perRow * 2 - 4)
			rows = 3;
		string shown = EDZ_QUtil.Short(text, perRow * 3 - 8);
		int h = rows * HUD_ROW_H;
		if (clip)
			clip.SetSize(availPx * m_HudS, h * m_HudS);
		t.SetSize(availPx * m_HudS, h * m_HudS);
		t.SetText(shown);
		if (dim)
			t.SetColor(0xFF8F8B7E);
		else
			t.SetColor(0xFFE6E1D6);
		TextWidget.Cast(line.FindAnyWidget("hl_count")).SetText(count);
		line.SetSize(436 * m_HudS, h * m_HudS);
		return h + HUD_LINE_GAP;
	}

	// the panel art stretches to the lines drawn
	protected void FitHudPanel(int linesHeight)
	{
		int total = HUD_TOP + linesHeight + HUD_BOTTOM;
		if (total < 84)
			total = 84;
		m_HudLinesPanel.SetSize(436 * m_HudS, (total - HUD_TOP) * m_HudS);
		if (m_HudTracker)
			{
			m_HudTracker.SetSize(460 * m_HudS, total * m_HudS);
			// PNH V11: top-right tracker grows downward.
			m_HudTracker.SetPos(12 * m_HudS, 36 * m_HudS);
		}
		if (m_HudPanelImg)
			m_HudPanelImg.SetSize(460 * m_HudS, total * m_HudS);
	}

	// everything FillTracker draws, as one string: id, name and each objective's text, state and count
	protected string HudSignature(EDZ_QStateQuest q)
	{
		string s = q.ID + "|" + q.Name;
		if (q.PNHTimeLeft >= 0)
			s += "|timed";
		foreach (EDZ_QObjectiveInfo o : q.Objectives)
			s += "|" + o.Index.ToString() + o.Text + o.Done.ToString() + o.Active.ToString() + o.Count.ToString();
		return s;
	}

	// the only per-frame text on the tracker: the distance back to the turn-in NPC
	protected void UpdateReturnDistance(EDZ_QStateQuest q)
	{
		foreach (EDZ_QObjectiveInfo contact : q.Objectives)
		{
			int contactSlot;
			if (contact.Active && !contact.Done && contact.HasPos && m_PNHDistanceSlots.Find(contact.Index, contactSlot) && GetGame().GetPlayer() && contactSlot < m_HudLineWidgets.Count())
			{
				TextWidget contactCount = TextWidget.Cast(m_HudLineWidgets[contactSlot].FindAnyWidget("hl_count"));
				if (contactCount)
					contactCount.SetText(EDZ_QUtil.Meters(vector.Distance(GetGame().GetPlayer().GetPosition(), contact.Pos)));
			}
		}
		foreach (EDZ_QObjectiveInfo o : q.Objectives)
		{
			if (o.Index != 99 || !o.HasPos || !GetGame().GetPlayer() || m_HudLineWidgets.Count() < 2)
				continue;
			TextWidget c = TextWidget.Cast(m_HudLineWidgets[1].FindAnyWidget("hl_count"));
			if (c)
				c.SetText(EDZ_QUtil.Meters(vector.Distance(GetGame().GetPlayer().GetPosition(), o.Pos)));
		}
	}

	protected string CountText(EDZ_QObjectiveInfo o)
	{
		if (o.Type == EDZ_QConst.OBJ_TALK && o.Active && !o.Done && o.HasPos && GetGame().GetPlayer())
			return EDZ_QUtil.Meters(vector.Distance(GetGame().GetPlayer().GetPosition(), o.Pos));
		if (o.Target > 1)
			return o.Count.ToString() + " / " + o.Target.ToString();
		return "";
	}

	protected void FillTracker(EDZ_QStateQuest q)
	{
		m_PNHDistanceSlots.Clear();
		if (m_PNHClock && q.PNHTimeLeft >= 0)
		{
			m_HudTitle.SetSize(334 * m_HudS, 30 * m_HudS);
			m_HudTitle.SetText(EDZ_QUtil.Short(EDZ_QUtil.Upper(q.Name), 30));
		}
		else
		{
			m_HudTitle.SetSize(436 * m_HudS, 30 * m_HudS);
			m_HudTitle.SetText(EDZ_QUtil.Short(EDZ_QUtil.Upper(q.Name), 40));
		}
		foreach (Widget lw : m_HudLineWidgets)
			lw.Show(false);
		array<EDZ_QObjectiveInfo> done = new array<EDZ_QObjectiveInfo>;
		array<EDZ_QObjectiveInfo> live = new array<EDZ_QObjectiveInfo>;
		array<EDZ_QObjectiveInfo> later = new array<EDZ_QObjectiveInfo>;
		EDZ_QObjectiveInfo back;
		foreach (EDZ_QObjectiveInfo o : q.Objectives)
		{
			if (o.Index == 99)
				back = o;
			else if (o.Done)
				done.Insert(o);
			else if (o.Active)
				live.Insert(o);
			else
				later.Insert(o);
		}
		int slot = 0;
		int y = 0;
		if (back)
		{
			// everything done: one summary line and the way back
			y += HudLine(slot, y, "mk_done", "Todos os objetivos concluídos", "", true);
			slot++;
			string dist = "";
			if (back.HasPos && GetGame().GetPlayer())
				dist = EDZ_QUtil.Meters(vector.Distance(GetGame().GetPlayer().GetPosition(), back.Pos));
			y += HudLine(slot, y, "mk_quest_turnin", back.Text, dist, false);
			FitHudPanel(y);
			return;
		}
		if (done.Count() == 1)
		{
			y += HudLine(slot, y, "mk_done", done[0].Text, "", true);
			slot++;
		}
		else if (done.Count() > 1)
		{
			y += HudLine(slot, y, "mk_done", done.Count().ToString() + " objetivos concluídos", "", true);
			slot++;
		}
		int remaining = live.Count() + later.Count();
		int shown = 0;
		for (int i = 0; i < live.Count() && slot < HUD_LINES; i++)
		{
			if (slot == HUD_LINES - 1 && remaining - shown > 1)
				break;
			if (live[i].Type == EDZ_QConst.OBJ_TALK && live[i].HasPos)
				m_PNHDistanceSlots.Insert(live[i].Index, slot);
			y += HudLine(slot, y, EDZ_QIcons.Objective(live[i]), live[i].Text, CountText(live[i]), false);
			slot++;
			shown++;
		}
		for (int j = 0; j < later.Count() && slot < HUD_LINES; j++)
		{
			if (slot == HUD_LINES - 1 && remaining - shown > 1)
				break;
			y += HudLine(slot, y, EDZ_QIcons.Objective(later[j]), later[j].Text, "", true);
			slot++;
			shown++;
		}
		int more = remaining - shown;
		if (more > 0 && slot < HUD_LINES)
			y += HudLine(slot, y, "mk_quest_active", "+" + more.ToString() + " a mais", "", true);
		FitHudPanel(y);
	}

	protected int PNHRemaining(EDZ_QStateQuest q)
	{
		if (q.PNHTimeLeft < 0)
			return -1;
		int elapsed = Math.Floor(GetGame().GetTickTime() - m_PNHStateAt);
		return Math.Max(0, q.PNHTimeLeft - elapsed);
	}

	protected string PNHPad(int v)
	{
		if (v < 10)
			return "0" + v.ToString();
		return v.ToString();
	}

	protected string PNHFormatClock(int seconds)
	{
		int minutes = seconds / 60;
		int hours = minutes / 60;
		if (hours > 0)
			return PNHPad(hours) + ":" + PNHPad(minutes % 60) + ":" + PNHPad(seconds % 60);
		return PNHPad(minutes) + ":" + PNHPad(seconds % 60);
	}

	protected void PNHUpdateClock(EDZ_QStateQuest q)
	{
		if (!m_PNHClock)
			return;
		int left = PNHRemaining(q);
		if (m_PNHClockKey == q.ID && m_PNHClockValue == left)
			return;
		m_PNHClockKey = q.ID;
		m_PNHClockValue = left;
		m_PNHClock.Show(left >= 0);
		if (left < 0)
			return;
		m_PNHClock.SetText(PNHFormatClock(left));
		int color = 0xFFF0F0F0;
		if (left <= 30)
			color = 0xFFFF6262;
		else if (left <= 60)
			color = 0xFFDCA65D;
		m_PNHClock.SetColor(color);
	}

	protected void PNHCheckDeadlines()
	{
		if (!m_State || !GetGame().GetPlayer())
			return;
		float now = GetGame().GetTickTime();
		if (m_PNHLastCheck >= 0 && now - m_PNHLastCheck < 1.0)
			return;
		m_PNHLastCheck = now;
		EDZ_QStateQuest tracked = m_State.TrackedQuest();
		foreach (EDZ_QStateQuest quest : m_State.Quests)
		{
			int left = PNHRemaining(quest);
			if (left <= 0 || left > 30)
				continue;
			if (tracked && quest.ID == tracked.ID && m_State.HudTracker && m_HudMode == HUD_MODE_FULL)
				continue;
			int warnedAt;
			if (m_PNHWarned.Find(quest.ID, warnedAt) && warnedAt == quest.PNHAcceptedAt)
				continue;
			m_PNHWarned.Set(quest.ID, quest.PNHAcceptedAt);
			NotificationSystem.AddNotificationExtended(3, "Prazo da missão", quest.Name + " - " + PNHFormatClock(left), EDZ_QIcons.Path("mk_quest_active"));
		}
	}

	void UpdateHud()
	{
		PNHCheckDeadlines();
        if (m_Menu || GetGame().GetUIManager().GetMenu())
        {
            if (m_HudRoot)
                m_HudRoot.Show(false);
            return;
        }
		if (!m_State || !GetGame().GetPlayer() || m_State.Quests.Count() == 0 || (!m_State.HudTracker && !m_State.HudMarker))
		{
			if (m_HudRoot)
				m_HudRoot.Show(false);
			return;
		}
		if (!m_HudRoot)
			CreateHud();
		m_HudRoot.Show(true);
		EDZ_QStateQuest q = m_State.TrackedQuest();
		if (!q)
		{
			m_HudRoot.Show(false);
			return;
		}
		if (m_PNHKeyHint)
        {
            m_PNHKeyHint.Show(true);
            if (m_HudMode == HUD_MODE_OFF)
                m_PNHKeyHint.SetText("[K] Exibir HUD de missões");
            else if (m_HudMode == HUD_MODE_MARKER)
                m_PNHKeyHint.SetText("[K] Apenas marcador");
            else
                m_PNHKeyHint.SetText("[K] Alternar HUD de missões");
        }
        bool tracker = m_State.HudTracker && m_HudMode == HUD_MODE_FULL;
		m_HudTracker.Show(tracker);
		if (tracker)
		{
			string sig = HudSignature(q);
			if (sig != m_HudSig)
			{
				m_HudSig = sig;
				FillTracker(q);
			}
			else
				UpdateReturnDistance(q);
			PNHUpdateClock(q);
		}

		EDZ_QObjectiveInfo mo = MarkerObjective(q);
		if (m_HudMode == HUD_MODE_OFF || !m_State.HudMarker || !mo)
		{
			m_HudMarker.Show(false);
			return;
		}
		int sx, sy;
		GetScreenSize(sx, sy);
		vector sp = GetGame().GetScreenPos(mo.Pos + "0 2 0");
		bool onScreen = sp[2] > 0 && sp[0] > 0 && sp[1] > 0 && sp[0] < sx && sp[1] < sy;
		if (!onScreen)
		{
			m_HudMarker.Show(false);
			return;
		}
		float dist = vector.Distance(GetGame().GetPlayer().GetPosition(), mo.Pos);
		// PNH V11: 32 px up close, 20 px at long distance
		float t = (dist - 50) / 950;
		if (t < 0)
			t = 0;
		if (t > 1)
			t = 1;
		float size = 32 - 12 * t;
		string markerIcon = "hud_marker";
		if (mo.Index == 99)
			markerIcon = "mk_quest_turnin";
		else if (mo.Type == EDZ_QConst.OBJ_TALK)
			markerIcon = "mk_obj_talk";
		string markerPath = EDZ_QIcons.Path(markerIcon);
		if (m_PNHV12MarkerPath != markerPath)
		{
			EDZ_QIcons.Set(m_HudMarkerImg, markerIcon);
			m_PNHV12MarkerPath = markerPath;
		}
		m_HudMarkerImg.SetSize(size * m_HudS, size * m_HudS);
		m_HudMarkerImg.SetPos((240 - size) / 2 * m_HudS, 28 * m_HudS);
		m_HudMarker.SetPos(sp[0] - 120 * m_HudS, sp[1] - (28 + size) * m_HudS);
		m_HudMarkerText.SetText(EDZ_QUtil.Meters(dist));
		m_HudMarker.Show(true);
	}

	// ---------------- vanilla map ----------------

	void AddMapMarks(MapWidget mapWidget)
	{
		if (!mapWidget || !m_State || !m_State.MapMarkers)
			return;
		mapWidget.ClearUserMarks();
		int white = ARGB(255, 255, 255, 255);
		foreach (EDZ_QNpcMark nm : m_State.Npcs)
		{
			string icon = "mk_npc_map";
			if (nm.Kind == "available")
				icon = "mk_quest_available";
			else if (nm.Kind == "turnin")
				icon = "mk_quest_turnin";
			mapWidget.AddUserMark(nm.Pos, nm.Name, white, EDZ_QIcons.Path(icon));
		}
		foreach (EDZ_QStateQuest q : m_State.Quests)
		{
			foreach (EDZ_QObjectiveInfo o : q.Objectives)
			{
				if (!o.HasPos || o.Done || !o.Active || o.Index == 99)
					continue;
				string label = EDZ_QUtil.Short(q.Name, 24) + ": " + EDZ_QUtil.Short(o.Text, 28);
				if (q.ID == m_State.Tracked)
					label = "* " + label;
				mapWidget.AddUserMark(o.Pos, label, white, EDZ_QIcons.Path(EDZ_QIcons.Objective(o)));
			}
		}
	}
}
