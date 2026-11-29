// EDZ_Quests - server side: config, NPCs, the quest engine (accept / progress / turn-in), achievements, player files,
// rewards, notifications, webhook, RPC handlers. Nothing here runs on clients.
// Lives in 5_Mission (static-memory budget); 4_World code reaches it through EDZ_QuestServerAPI (EDZ_QuestBridge.c).

class EDZ_QRestCallback extends RestCallback
{
	override void OnError(int errorCode)
	{
		Print("[EDZ_Quests] webhook error " + errorCode.ToString());
	}

	override void OnTimeout()
	{
		Print("[EDZ_Quests] webhook timeout");
	}

	override void OnSuccess(string data, int dataSize)
	{
	}
}

// One budget per player, spent by the RPCs that cost the server the most: the menu payload serializes every visible
// quest, the achievement list every medal, while a track or a close costs almost nothing. The bucket refills over
// time, so normal play never notices it and a flood loses most of its requests. Dropped requests are not answered:
// a client that loops on an answer would only feed itself.
class EDZ_QRpcBudget
{
	float Tokens;
	float At;
}

class EDZ_QRpcGuard
{
	static const float CAPACITY = 30.0;      // burst a player may spend at once
	static const float REFILL = 10.0;        // tokens per second (GetTickTime() is in seconds, not milliseconds)
	static const float FORGET_AFTER = 900.0; // a bucket idle this long (15 min) belongs to a player who left without a clean disconnect

	ref map<string, ref EDZ_QRpcBudget> m_Buckets;
	float m_LastSweep;
	int m_Dropped;
	float m_LastReport;

	void EDZ_QRpcGuard()
	{
		m_Buckets = new map<string, ref EDZ_QRpcBudget>;
	}

	// the full menu and the achievement list are the expensive answers; refresh is a menu too, but smaller
	static int Cost(int sub, string arg)
	{
		if (sub == EDZ_QConst.C2S_OPEN)
			return (arg == "refresh") ? 3 : 6;
		if (sub == EDZ_QConst.C2S_CARD)
			return 3;
		if (sub == EDZ_QConst.C2S_ACH)
			return 5;
		if (sub == EDZ_QConst.C2S_ADMIN)
			return 6;
		if (sub == EDZ_QConst.C2S_TRACK || sub == EDZ_QConst.C2S_CLOSE)
			return 1;
		return 2;
	}

	bool Allow(string uid, int sub, string arg, float now)
	{
		if (uid == "")
			return false;
		EDZ_QRpcBudget b;
		if (!m_Buckets.Find(uid, b))
		{
			b = new EDZ_QRpcBudget;
			b.Tokens = CAPACITY;
			b.At = now;
			m_Buckets.Set(uid, b);
		}
		float elapsed = now - b.At;
		if (elapsed > 0)
		{
			if (elapsed > FORGET_AFTER)
				elapsed = FORGET_AFTER;
			b.Tokens = Math.Min(CAPACITY, b.Tokens + elapsed * REFILL);
			b.At = now;
		}
		int cost = Cost(sub, arg);
		if (b.Tokens < cost)
		{
			m_Dropped++;
			Report(now);
			return false;
		}
		b.Tokens -= cost;
		return true;
	}

	void Forget(string uid)
	{
		m_Buckets.Remove(uid);
	}

	// a kick or a crash can skip OnPlayerDisconnect: stale buckets go away once a minute, never during normal play
	void Sweep(float now)
	{
		if (now - m_LastSweep < 60.0)
			return;
		m_LastSweep = now;
		TStringArray keys = m_Buckets.GetKeyArray();
		foreach (string k : keys)
		{
			EDZ_QRpcBudget b;
			if (m_Buckets.Find(k, b) && now - b.At > FORGET_AFTER)
				m_Buckets.Remove(k);
		}
	}

	// one line a minute at most: a flood must not become a log flood
	void Report(float now)
	{
		if (now - m_LastReport < 60.0)
			return;
		m_LastReport = now;
		Print("[EDZ_Quests] RPC limit: " + m_Dropped.ToString() + " request(s) dropped");
		m_Dropped = 0;
	}
}

class EDZ_QuestServer extends EDZ_QuestServerAPI
{
	protected static ref EDZ_QuestServer s_Instance;

	ref EDZ_QSettings m_Settings;
	ref EDZ_QQuests m_Quests;
	ref EDZ_QNPCs m_NPCs;
	ref EDZ_QAchievements m_Achievements;
	ref map<string, ref EDZ_QPlayerData> m_Players;   // online players' files, keyed by uid
	ref map<string, PlayerBase> m_Online;             // uid -> player
	ref TStringArray m_Dirty;                          // uids with unsaved changes
	ref array<Object> m_NpcObjects;                    // same index as m_NPCs.NPCs (EDZ_QuestNPC or EDZ_QuestBoard), null where the spawn failed
	ref map<string, vector> m_LastPos;                 // distance sampling
	ref map<string, float> m_Playtime;                 // fractional seconds not yet written to the stat
	ref array<float> m_NpcNextIdle;                   // per NPC (same index as m_NpcObjects): tick time of the next idle gesture
	ref array<float> m_NpcEmoteEnd;                   // tick time to end the held pose, 0 = none
	ref array<bool> m_NpcFacing;                      // turned towards a player
	int m_FilesUpdated;                                // config files rewritten in the current layout at this load (AutoUpdateFiles)
	int m_FilesOld;                                    // config files of an older layout left as they are at this load
	ref map<string, Object> m_Stashes;                 // "<uid>|<quest>|<objective>" -> the container placed for that player
	ref map<string, ref array<Object>> m_ObjectSets;   // object set name -> what it spawned
	ref map<string, ref array<Object>> m_Spawns;       // "<uid>|<quest>|<objective>" -> targets still alive ("shared|..." for Shared objectives)
	ref map<string, int> m_SharedKills;                // "shared|<quest>|<objective>" -> player kills made from that set
	ref array<int> m_NpcWalkState;                     // per NPC: 0 standing, 1 on the way to m_NpcWalkTarget
	ref array<int> m_NpcWalkIdx;                       // route point last headed for
	ref array<float> m_NpcWalkNext;                    // tick time the next leg may start
	ref array<float> m_NpcWalkDeadline;                // a leg is given up after this
	ref array<vector> m_NpcWalkTarget;
	ref map<string, int> m_EngagedNpc;                 // uid -> NPC index while that player's menu is open there
	ref map<string, float> m_EngagedAt;
	ref TStringArray m_ActionLog;                      // admins who asked for action class names in the status line
	float m_LastInvCheck;
	float m_LastDistance;
	float m_LastSave;
	bool m_Running;
	bool m_ConfigBad;                                   // a JSON file failed to load this time: previous content kept, no pruning
	bool m_AnySharedKill;                               // any Shared kill objective in the config (skips the per-kill scan otherwise)
	ref map<string, EDZ_QQuestDef> m_QuestIndex;        // id -> quest
	ref map<string, float> m_SpawnFail;                 // spawn key -> time of the last failed spawn attempt (retry throttle)
	// spawn guard (0.9.0): a spot that removes what is spawned there (an Expansion safe zone kills infected and AI on the
	// spot) used to be respawned every tick for ever. Three fresh sets gone within seconds without a kill = pause + say so.
	static const int SPAWN_WIPE_SECONDS = 20;
	static const int SPAWN_WIPE_LIMIT = 3;
	static const int SPAWN_HOLD_SECONDS = 600;
	ref map<string, float> m_SpawnAt;                   // spawn key -> when its targets were last spawned
	ref map<string, int> m_SpawnProgress;               // spawn key -> kills counted at that moment
	ref map<string, int> m_SpawnWipes;                  // spawn key -> times running that fresh targets vanished without a kill
	ref map<string, float> m_SpawnHold;                 // spawn key -> no spawning before this time
	int m_HardlineQuests;                               // quests that use HardlineReputation / RequiredHardlineReputation (Expansion Hardline, optional)
	bool m_HardlineWarned;                              // said once that Hardline is loaded with its reputation switched off
	int m_TickCount;
	bool m_Dressing;
	ref EDZ_QRpcGuard m_RpcGuard;                       // per-player RPC budget (flood protection)
	float m_LastReload;                                 // last admin "reload", to keep it from being hammered

	static EDZ_QuestServer Get()
	{
		if (!s_Instance)
		{
			s_Instance = new EDZ_QuestServer();
			EDZ_QuestServerAPI.Register(s_Instance);
		}
		return s_Instance;
	}

	void EDZ_QuestServer()
	{
		m_Settings = new EDZ_QSettings;
		m_Quests = new EDZ_QQuests;
		m_NPCs = new EDZ_QNPCs;
		m_Achievements = new EDZ_QAchievements;
		m_Players = new map<string, ref EDZ_QPlayerData>;
		m_Online = new map<string, PlayerBase>;
		m_Dirty = new TStringArray;
		m_NpcObjects = new array<Object>;
		m_LastPos = new map<string, vector>;
		m_Playtime = new map<string, float>;
		m_NpcNextIdle = new array<float>;
		m_NpcEmoteEnd = new array<float>;
		m_NpcFacing = new array<bool>;
		m_Stashes = new map<string, Object>;
		m_ObjectSets = new map<string, ref array<Object>>;
		m_SharedKills = new map<string, int>;
		m_NpcWalkState = new array<int>;
		m_NpcWalkIdx = new array<int>;
		m_NpcWalkNext = new array<float>;
		m_NpcWalkDeadline = new array<float>;
		m_NpcWalkTarget = new array<vector>;
		m_EngagedNpc = new map<string, int>;
		m_EngagedAt = new map<string, float>;
		m_ActionLog = new TStringArray;
		m_Spawns = new map<string, ref array<Object>>;
		m_RpcGuard = new EDZ_QRpcGuard;
	}

	override bool IsDressing()
	{
		return m_Dressing;
	}

	// ---------------- lifecycle ----------------

	void OnServerStart()
	{
		if (m_Running)
			return;
		m_Running = true;
		LoadConfig();
		// The world part waits until mission init is over. An NPC is a player-type entity, so creating one runs every
		// mod's player constructor, and inside MissionServer.OnInit other mods have not finished their own start-up
		// (Knock Knock AI reads a config there that it only creates after super.OnInit(), so each NPC logged a
		// "NULL pointer to instance" at server start). The call queue first ticks once the mission has loaded.
		GetGame().GetCallQueue(CALL_CATEGORY_SYSTEM).CallLater(this.StartWorld, 1000, false);
	}

	void StartWorld()
	{
		if (!m_Running)
			return;
		SpawnNPCs();
		RecountObjectSets();
		ArmTick();
		Print("[EDZ_Quests] " + EDZ_QConst.VERSION + " started: " + m_Quests.Quests.Count().ToString() + " quests, " + m_NPCs.NPCs.Count().ToString() + " NPCs, " + m_Achievements.Entries.Count().ToString() + " achievements");
		SelfTest();
	}

	void ArmTick()
	{
		GetGame().GetCallQueue(CALL_CATEGORY_SYSTEM).Remove(this.Tick);
		int ms = Math.Round(m_Settings.TickSeconds * 1000);
		if (ms < 200)
			ms = 200;
		GetGame().GetCallQueue(CALL_CATEGORY_SYSTEM).CallLater(this.Tick, ms, true);
	}

	void OnServerStop()
	{
		if (!m_Running)
			return;
		GetGame().GetCallQueue(CALL_CATEGORY_SYSTEM).Remove(this.StartWorld);
		GetGame().GetCallQueue(CALL_CATEGORY_SYSTEM).Remove(this.Tick);
		SaveAll(true);
		m_Running = false;
	}

	void OnPlayerConnect(PlayerBase player, PlayerIdentity identity)
	{
		if (!player || !identity)
			return;
		string uid = identity.GetId();
		EDZ_QPlayerData pd = LoadPlayer(uid, identity.GetName());
		if (pd.FirstSeenAt == 0)
			pd.FirstSeenAt = EDZ_QUtil.NowSeconds();
		pd.LastSeenAt = EDZ_QUtil.NowSeconds();
		m_Players.Set(uid, pd);
		m_Online.Set(uid, player);
		m_LastPos.Set(uid, player.GetPosition());
		m_Playtime.Set(uid, 0);
		MarkDirty(uid);
		GetGame().GetCallQueue(CALL_CATEGORY_SYSTEM).CallLater(this.OnPlayerReady, 12000, false, player);   // SYSTEM: the GUI queue never ticks on a dedicated server (NO_GUI)
	}

	// a little after connect: auto-accept quests, push the HUD state
	void OnPlayerReady(PlayerBase player)
	{
		if (!player || !player.GetIdentity())
			return;
		EDZ_QPlayerData pd = GetData(player);
		if (!pd)
			return;
		Reconcile(pd);
		foreach (EDZ_QQuestDef q : m_Quests.Quests)
		{
			string why;
			if (q.AutoAccept && !pd.FindActive(q.ID) && CanTake(pd, q, why))
				Accept(player, q.ID, null, true);
		}
		EnsureStashes(player, pd);
		EnsureSpawns(player, pd);
		RecountObjectSets();
		SendState(player);
	}

	// a config edit can add or remove objectives of a quest a player already holds: keep the progress list in step
	void Reconcile(EDZ_QPlayerData pd)
	{
		if (!pd)
			return;
		bool changed = false;
		foreach (EDZ_QActive act : pd.Active)
		{
			EDZ_QQuestDef q = FindQuest(act.QuestID);
			if (!q)
				continue;
			int want = q.Objectives.Count();
			while (act.Objectives.Count() > want)
			{
				act.Objectives.Remove(act.Objectives.Count() - 1);
				changed = true;
			}
			for (int i = act.Objectives.Count(); i < want; i++)
			{
				EDZ_QObjectiveProgress pr = new EDZ_QObjectiveProgress;
				pr.Index = i;
				if (q.Objectives[i].Type == EDZ_QConst.OBJ_STAT)
					pr.Start = pd.GetStat(q.Objectives[i].Stat);
				act.Objectives.Insert(pr);
				changed = true;
			}
			for (int k = 0; k < act.Objectives.Count(); k++)
			{
				if (act.Objectives[k].Index != k)
				{
					act.Objectives[k].Index = k;
					changed = true;
				}
			}
		}
		if (changed)
		{
			Print("[EDZ_Quests] " + pd.Name + ": objective progress reconciled with the current quest definitions");
			MarkDirty(pd.UID);
		}
	}

	void OnPlayerDisconnect(PlayerBase player)
	{
		if (!player)
			return;
		string uid = "";
		if (player.GetIdentity())
		{
			uid = player.GetIdentity().GetId();
		}
		else
		{
			// the identity can already be gone here (vanilla MissionServer note): find the uid by the player object
			foreach (string ou, PlayerBase op : m_Online)
			{
				if (op == player)
					uid = ou;
			}
		}
		if (uid == "")
			return;
		EDZ_QPlayerData pd;
		if (m_Players.Find(uid, pd))
		{
			FlushPlaytime(uid, pd);
			pd.LastSeenAt = EDZ_QUtil.NowSeconds();
			SavePlayer(pd);
		}
		m_Players.Remove(uid);
		m_Online.Remove(uid);
		m_LastPos.Remove(uid);
		m_Playtime.Remove(uid);
		if (m_RpcGuard)
			m_RpcGuard.Forget(uid);
		RemoveAllSpawnsOf(uid);
		RecountObjectSets();
		int d = m_Dirty.Find(uid);
		if (d >= 0)
			m_Dirty.Remove(d);
	}

	// ---------------- config ----------------

	void LoadConfig()
	{
		MakeDirectory(EDZ_QConst.DIR);
		MakeDirectory(EDZ_QConst.DIR_PLAYERS);

		EDZ_QSettings oldSettings = m_Settings;
		EDZ_QQuests oldQuests = m_Quests;
		EDZ_QNPCs oldNpcs = m_NPCs;
		EDZ_QAchievements oldAch = m_Achievements;
		m_ConfigBad = false;
		m_FilesUpdated = 0;
		m_FilesOld = 0;
		m_Settings = new EDZ_QSettings;
		if (FileExist(EDZ_QConst.FILE_SETTINGS))
		{
			if (!EDZ_QJson<EDZ_QSettings>.LoadFile(EDZ_QConst.FILE_SETTINGS, m_Settings))
			{
				m_ConfigBad = true;
				if (oldSettings)
					m_Settings = oldSettings;
				else
					m_Settings.AutoUpdateFiles = false;   // what the owner wants is in the file that did not load: rewrite nothing
			}
			else if (OldFile(EDZ_QConst.FILE_SETTINGS, "Settings.json", EDZ_QFiles.SettingsMarks(), false))
				EDZ_QJson<EDZ_QSettings>.SaveFile(EDZ_QConst.FILE_SETTINGS, m_Settings, EDZ_QNotes.Settings(), EDZ_QNotes.HEADER);
		}
		else
			EDZ_QJson<EDZ_QSettings>.SaveFile(EDZ_QConst.FILE_SETTINGS, m_Settings, EDZ_QNotes.Settings(), EDZ_QNotes.HEADER);

		m_Quests = new EDZ_QQuests;
		if (FileExist(EDZ_QConst.FILE_QUESTS))
		{
			if (!EDZ_QJson<EDZ_QQuests>.LoadFile(EDZ_QConst.FILE_QUESTS, m_Quests))
			{
				m_ConfigBad = true;
				if (oldQuests)
					m_Quests = oldQuests;
			}
			else if (m_Quests.Quests.Count() > 0 && OldFile(EDZ_QConst.FILE_QUESTS, "Quests.json", EDZ_QFiles.QuestMarks(), false))
			{
				// written before the quest folder is read: what is saved here is what this file held, nothing more
				foreach (EDZ_QQuestDef oq : m_Quests.Quests)
				{
					if (oq.RewardPicks < 1)
						oq.RewardPicks = 1;
				}
				EDZ_QJson<EDZ_QQuests>.SaveFile(EDZ_QConst.FILE_QUESTS, m_Quests, EDZ_QNotes.Quests(), EDZ_QNotes.HEADER);
			}
		}
		else
		{
			EDZ_QDefaults.FillQuests(m_Quests);
			EDZ_QJson<EDZ_QQuests>.SaveFile(EDZ_QConst.FILE_QUESTS, m_Quests, EDZ_QNotes.Quests(), EDZ_QNotes.HEADER);
		}
		LoadQuestFolder();

		m_NPCs = new EDZ_QNPCs;
		if (FileExist(EDZ_QConst.FILE_NPCS))
		{
			if (!EDZ_QJson<EDZ_QNPCs>.LoadFile(EDZ_QConst.FILE_NPCS, m_NPCs))
			{
				m_ConfigBad = true;
				if (oldNpcs)
					m_NPCs = oldNpcs;
			}
			else
			{
				bool boardsRenamed = RenameOldBoards();
				if (m_NPCs.NPCs.Count() > 0 && OldFile(EDZ_QConst.FILE_NPCS, "NPCs.json", EDZ_QFiles.NpcMarks(), boardsRenamed))
					EDZ_QJson<EDZ_QNPCs>.SaveFile(EDZ_QConst.FILE_NPCS, m_NPCs, EDZ_QNotes.NPCs(), EDZ_QNotes.HEADER);
			}
		}
		else
		{
			EDZ_QDefaults.FillNPCs(m_NPCs);
			EDZ_QJson<EDZ_QNPCs>.SaveFile(EDZ_QConst.FILE_NPCS, m_NPCs, EDZ_QNotes.NPCs(), EDZ_QNotes.HEADER);
		}

		m_Achievements = new EDZ_QAchievements;
		if (FileExist(EDZ_QConst.FILE_ACHIEVEMENTS))
		{
			if (!EDZ_QJson<EDZ_QAchievements>.LoadFile(EDZ_QConst.FILE_ACHIEVEMENTS, m_Achievements))
			{
				m_ConfigBad = true;
				if (oldAch)
					m_Achievements = oldAch;
			}
			else if (m_Achievements.Entries.Count() > 0 && OldFile(EDZ_QConst.FILE_ACHIEVEMENTS, "Achievements.json", EDZ_QFiles.AchievementMarks(), false))
				EDZ_QJson<EDZ_QAchievements>.SaveFile(EDZ_QConst.FILE_ACHIEVEMENTS, m_Achievements, EDZ_QNotes.Achievements(), EDZ_QNotes.HEADER);
		}
		else
		{
			EDZ_QDefaults.FillAchievements(m_Achievements);
			EDZ_QJson<EDZ_QAchievements>.SaveFile(EDZ_QConst.FILE_ACHIEVEMENTS, m_Achievements, EDZ_QNotes.Achievements(), EDZ_QNotes.HEADER);
		}

		ValidateQuests();
		BuildQuestIndex();
		if (m_ConfigBad)
			Print("[EDZ_Quests] CONFIG ERROR: a JSON file failed to load (see the parse error above); the previous content of that file is kept in memory and quests with unknown ids are NOT removed from players until it loads");
		if (m_FilesUpdated > 0)
			Print("[EDZ_Quests] " + m_FilesUpdated.ToString() + " config file(s) written by an older version were brought up to " + EDZ_QConst.VERSION + ": the new fields are in, each with its note. The files as they were are in profiles/EDZ_Quests/Backup/before-" + EDZ_QConst.VERSION + ". To stop the mod rewriting files set AutoUpdateFiles to 0 in Settings.json");
		if (m_FilesOld > 0)
			Print("[EDZ_Quests] " + m_FilesOld.ToString() + " config file(s) are in an older layout and were left as they are (AutoUpdateFiles is 0, or no backup could be made): the fields they lack count as their defaults");
		MakeDirectory(EDZ_QConst.DIR_OBJECTSETS);
		Print("[EDZ_Quests] settings: tick=" + m_Settings.TickSeconds.ToString() + " admins=" + m_Settings.AdminUIDs.Count().ToString() + " maxActive=" + m_Settings.MaxActiveQuests.ToString());
	}

	// ---------------- files from an older version ----------------
	// A file written by an older version lacks the fields added since. They count as their defaults either way. With
	// AutoUpdateFiles on, the file is also rewritten in the current layout, every field with its note, after the file
	// as it was went to EDZ_Quests/Backup/before-<version>/ (once: a copy already there is never overwritten). Only a
	// file that has just loaded cleanly gets here; one that failed to parse is never touched.
	// True = the caller rewrites the file now. force = rewrite even when no field is missing (a value was converted).
	bool OldFile(string path, string rel, TStringArray marks, bool force)
	{
		if (!force && EDZ_QFiles.Mentions(path, marks))
			return false;
		if (!m_Settings.AutoUpdateFiles)
		{
			m_FilesOld++;
			return false;
		}
		if (!EDZ_QFiles.Keep(path, rel))
		{
			Print("[EDZ_Quests] " + rel + " is from an older version but could not be copied to " + EDZ_QFiles.BackupDir() + ", so it is left as it is");
			m_FilesOld++;
			return false;
		}
		m_FilesUpdated++;
		return true;
	}

	// 0.8.8 dropped the three vanilla-model boards; an entry that still names one becomes the poster board, so the
	// giver is there after the update instead of "class could not be created". True when any entry was changed.
	bool RenameOldBoards()
	{
		bool any = false;
		foreach (EDZ_QNPCDef bd : m_NPCs.NPCs)
		{
			string bc = EDZ_QUtil.Lower(bd.ClassName);
			if (bc == "edz_questboard1" || bc == "edz_questboard2" || bc == "edz_questboard3")
			{
				Print("[EDZ_Quests] NPC '" + bd.Name + "': class " + bd.ClassName + " no longer exists (0.8.8), EDZ_QuestBoard is used in its place");
				bd.ClassName = "EDZ_QuestBoard";
				any = true;
			}
		}
		if (any && !m_Settings.AutoUpdateFiles)
			Print("[EDZ_Quests] AutoUpdateFiles is 0: change those ClassName values to EDZ_QuestBoard in NPCs.json yourself");
		return any;
	}

	void ValidateQuests()
	{
		TStringArray seen = new TStringArray;
		for (int i = m_Quests.Quests.Count() - 1; i >= 0; i--)
		{
			EDZ_QQuestDef q = m_Quests.Quests[i];
			if (q.ID == "" || seen.Find(q.ID) >= 0)
			{
				Print("[EDZ_Quests] quest #" + i.ToString() + " has an empty or duplicate ID, skipped");
				m_Quests.Quests.Remove(i);
				continue;
			}
			seen.Insert(q.ID);
			if (q.Objectives.Count() == 0)
				Print("[EDZ_Quests] quest " + q.ID + " has no objectives; it completes the moment it is accepted");
			q.Repeat = EDZ_QUtil.Lower(q.Repeat);
			if (q.Repeat != "none" && q.Repeat != "daily" && q.Repeat != "weekly" && q.Repeat != "cooldown" && q.Repeat != "always")
				Print("[EDZ_Quests] quest " + q.ID + ": Repeat '" + q.Repeat + "' is not none/daily/weekly/cooldown/always, treated as none");
			if (q.FollowUp == q.ID)
			{
				Print("[EDZ_Quests] quest " + q.ID + ": FollowUp points at itself, cleared");
				q.FollowUp = "";
			}
			if (q.RequiredLevel > m_Settings.Levels.Count())
				Print("[EDZ_Quests] quest " + q.ID + ": RequiredLevel " + q.RequiredLevel.ToString() + " is above the last tier in Settings Levels (" + m_Settings.Levels.Count().ToString() + "), nobody can take it while levels are on");
			if (q.GiverNPC != "" && !FindNPC(q.GiverNPC))
				Print("[EDZ_Quests] quest " + q.ID + ": GiverNPC '" + q.GiverNPC + "' is not in NPCs.json");
			if (q.TurnInNPC != "" && q.TurnInNPC != "any" && !FindNPC(q.TurnInNPC))
				Print("[EDZ_Quests] quest " + q.ID + ": TurnInNPC '" + q.TurnInNPC + "' is not in NPCs.json");
			foreach (EDZ_QObjectiveDef o : q.Objectives)
			{
				o.Type = EDZ_QUtil.Lower(o.Type);
				if (o.Type == EDZ_QConst.OBJ_DELIVER)
				{
					o.Type = EDZ_QConst.OBJ_COLLECT;
					o.Consume = true;
				}
				if (o.Count < 1)
					o.Count = 1;
				if (o.HasPosition() && o.Position[1] == 0)
					o.Position = Snap(o.Position);
				if (o.Text == "")
					o.Text = AutoText(o);
			}
		}
		// Expansion Hardline reputation is optional: say once per load what the two quest fields do on this server
		m_HardlineQuests = 0;
		m_HardlineWarned = false;
		foreach (EDZ_QQuestDef hq : m_Quests.Quests)
		{
			if (hq.HardlineReputation != 0 || hq.RequiredHardlineReputation > 0)
				m_HardlineQuests++;
		}
		if (m_HardlineQuests > 0)
		{
			if (EDZ_QHardline.Loaded())
				Print("[EDZ_Quests] Expansion Hardline is loaded: " + m_HardlineQuests.ToString() + " quest(s) use HardlineReputation / RequiredHardlineReputation (they need UseReputation = 1 in Hardline's own settings)");
			else
				Print("[EDZ_Quests] WARNING " + m_HardlineQuests.ToString() + " quest(s) use HardlineReputation / RequiredHardlineReputation but DayZ Expansion Hardline is not on this server: no reputation is paid and the requirement is ignored (those quests are open)");
		}
		TStringArray seenA = new TStringArray;
		for (int j = m_Achievements.Entries.Count() - 1; j >= 0; j--)
		{
			EDZ_QAchievementDef a = m_Achievements.Entries[j];
			if (a.ID == "" || seenA.Find(a.ID) >= 0 || a.Stat == "")
			{
				Print("[EDZ_Quests] achievement #" + j.ToString() + " has an empty/duplicate ID or no Stat, skipped");
				m_Achievements.Entries.Remove(j);
				continue;
			}
			seenA.Insert(a.ID);
			if ((a.Classes.Count() > 0 || a.Weapons.Count() > 0) && !a.Filtered())
				Print("[EDZ_Quests] WARNING achievement '" + a.ID + "' has Classes/Weapons but its Stat '" + a.Stat + "' is not a kill stat: the lists are ignored");
			// tiered medals: at most five steps, each with a rising Threshold
			if (!a.Tiers)
				a.Tiers = new array<ref EDZ_QAchievementTier>;
			int maxTiers = EDZ_QMedals.MAX_TIERS;
			if (a.Tiers.Count() > maxTiers)
				Print("[EDZ_Quests] WARNING achievement '" + a.ID + "' has " + a.Tiers.Count().ToString() + " Tiers: only the first " + maxTiers.ToString() + " are used");
			int lastStep = 0;
			for (int ti = 0; ti < a.TierCount(); ti++)
			{
				EDZ_QAchievementTier step = a.Tiers[ti];
				int stepNo = ti + 1;
				if (!step.Rewards)
					step.Rewards = new array<ref EDZ_QItem>;
				if (step.Threshold < 1)
					Print("[EDZ_Quests] WARNING achievement '" + a.ID + "' step " + stepNo.ToString() + " has no Threshold: it counts as 1");
				else if (step.Threshold <= lastStep)
					Print("[EDZ_Quests] WARNING achievement '" + a.ID + "' step " + stepNo.ToString() + " Threshold " + step.Threshold.ToString() + " is not above the step before (" + lastStep.ToString() + "): both are earned together");
				if (step.Threshold > lastStep)
					lastStep = step.Threshold;
			}
		}
	}

	string AutoText(EDZ_QObjectiveDef o)
	{
		string what = "";
		if (o.Classes.Count() > 0)
		{
			what = EDZ_QUtil.DisplayName(o.Classes[0]);
			if (o.Classes.Count() > 1)
				what += " (+" + (o.Classes.Count() - 1).ToString() + " a mais)";
		}
		if (o.Type == EDZ_QConst.OBJ_TRAVEL)
			return "Vá até o local marcado";
		if (o.Type == EDZ_QConst.OBJ_COLLECT)
		{
			if (o.Consume)
				return "Entregue " + o.Count.ToString() + "x " + what;
			return "Colete " + o.Count.ToString() + "x " + what;
		}
		if (o.Type == EDZ_QConst.OBJ_KILL)
		{
			if (what == "")
				what = "qualquer alvo";
			return "Elimine " + o.Count.ToString() + "x " + what;
		}
		if (o.Type == EDZ_QConst.OBJ_ACTION)
			return "Realize: " + what + " x" + o.Count.ToString();
		if (o.Type == EDZ_QConst.OBJ_CRAFT)
			return "Fabrique " + o.Count.ToString() + "x " + what;
		if (o.Type == EDZ_QConst.OBJ_TALK)
			return "Fale com " + NPCName(o.NPC);
		if (o.Type == EDZ_QConst.OBJ_DRIVE)
		{
			if (what == "")
				what = "a vehicle";
			return "Dirija " + what;
		}
		if (o.Type == EDZ_QConst.OBJ_STAT)
			return "Aumente " + o.Stat + " em " + o.Count.ToString();
		return o.Type;
	}

	vector Snap(vector v)
	{
		if (v[1] == 0)
			v[1] = GetGame().SurfaceY(v[0], v[2]);
		return v;
	}

	// profiles\EDZ_Quests\Quests\*.json: one quest per file, for teams and sharing. Loaded in name order after Quests.json;
	// a file with the same ID as an entry in Quests.json replaces that entry.
	void LoadQuestFolder()
	{
		MakeDirectory(EDZ_QConst.DIR_QUESTS);
		TStringArray files = new TStringArray;
		string fileName;
		FileAttr attr;
		FindFileHandle fh = FindFile(EDZ_QConst.DIR_QUESTS + "/*.json", fileName, attr, FindFileFlags.ALL);
		if (fh)
		{
			if (fileName != "" && !(attr & FileAttr.DIRECTORY))
				files.Insert(fileName);
			while (FindNextFile(fh, fileName, attr))
			{
				if (fileName != "" && !(attr & FileAttr.DIRECTORY))
					files.Insert(fileName);
			}
			CloseFindFile(fh);
		}
		files.Sort();
		int added = 0;
		int replaced = 0;
		foreach (string f : files)
		{
			string path = EDZ_QConst.DIR_QUESTS + "/" + f;
			EDZ_QQuestDef q = new EDZ_QQuestDef;
			if (!EDZ_QJson<EDZ_QQuestDef>.LoadFile(path, q))
			{
				Print("[EDZ_Quests] quest file " + f + " could not be read, skipped");
			m_ConfigBad = true;
				continue;
			}
			if (q.ID == "")
			{
				Print("[EDZ_Quests] quest file " + f + " has no ID, skipped");
				continue;
			}
			if (OldFile(path, "Quests/" + f, EDZ_QFiles.QuestMarks(), false))
				EDZ_QJson<EDZ_QQuestDef>.SaveFile(path, q, EDZ_QNotes.Quests(), EDZ_QNotes.HEADER);
			int at = -1;
			for (int i = 0; i < m_Quests.Quests.Count(); i++)
			{
				if (m_Quests.Quests[i].ID == q.ID)
					at = i;
			}
			if (at >= 0)
			{
				m_Quests.Quests[at] = q;
				replaced++;
			}
			else
			{
				m_Quests.Quests.Insert(q);
				added++;
			}
		}
		if (files.Count() > 0)
			Print("[EDZ_Quests] quest folder: " + files.Count().ToString() + " files, " + added.ToString() + " added, " + replaced.ToString() + " replaced Quests.json entries");
	}

	// admin "export <quest id|all>": writes quests into the folder as single files (with the field notes)
	int ExportQuests(string which)
	{
		MakeDirectory(EDZ_QConst.DIR_QUESTS);
		int n = 0;
		foreach (EDZ_QQuestDef q : m_Quests.Quests)
		{
			if (which != "all" && q.ID != which)
				continue;
			string safe = "";
			for (int i = 0; i < q.ID.Length(); i++)
			{
				string ch = q.ID.Get(i);
				int code = ch.ToAscii();
				if ((code >= 97 && code <= 122) || (code >= 65 && code <= 90) || (code >= 48 && code <= 57) || code == 45 || code == 95)
					safe += ch;
				else
					safe += "_";
			}
			if (safe == "")
				safe = "quest";
			EDZ_QJson<EDZ_QQuestDef>.SaveFile(EDZ_QConst.DIR_QUESTS + "/" + safe + ".json", q, EDZ_QNotes.Quests(), EDZ_QNotes.HEADER);
			n++;
		}
		return n;
	}

	EDZ_QQuestDef FindQuest(string id)
	{
		EDZ_QQuestDef q;
		if (m_QuestIndex)
		{
			if (m_QuestIndex.Find(id, q))
				return q;
			return null;
		}
		foreach (EDZ_QQuestDef lq : m_Quests.Quests)
		{
			if (lq.ID == id)
				return lq;
		}
		return null;
	}

	// id -> quest map (FindQuest runs per player per active quest per tick) plus the checks that need every quest loaded
	void BuildQuestIndex()
	{
		m_QuestIndex = new map<string, EDZ_QQuestDef>;
		m_AnySharedKill = false;
		foreach (EDZ_QQuestDef q : m_Quests.Quests)
		{
			m_QuestIndex.Set(q.ID, q);
			foreach (EDZ_QObjectiveDef o : q.Objectives)
			{
				if (o.Shared && o.Type == EDZ_QConst.OBJ_KILL)
					m_AnySharedKill = true;
				if (o.Type == EDZ_QConst.OBJ_TRAVEL && o.Radius <= 0)
					Print("[EDZ_Quests] quest " + q.ID + ": a travel objective has Radius 0 and can never be reached");
				if (o.Consume && o.Type == EDZ_QConst.OBJ_COLLECT && (q.AutoComplete || q.TurnIn() == ""))
					Print("[EDZ_Quests] quest " + q.ID + ": a collect/deliver objective with Consume on a quest without a turn-in, the items are never taken");
			}
		}
		foreach (EDZ_QQuestDef fq : m_Quests.Quests)
		{
			if (fq.FollowUp != "" && !m_QuestIndex.Contains(fq.FollowUp))
				Print("[EDZ_Quests] quest " + fq.ID + ": FollowUp '" + fq.FollowUp + "' is not a known quest");
		}
		for (int l = 1; l < m_Settings.Levels.Count(); l++)
		{
			if (m_Settings.Levels[l].XP < m_Settings.Levels[l - 1].XP)
			{
				int tierNo = l + 1;
				Print("[EDZ_Quests] Settings Levels: tier " + tierNo.ToString() + " needs less XP than the tier before it, keep the ladder ascending");
			}
		}
	}

	EDZ_QNPCDef FindNPC(string id)
	{
		if (id == "")
			return null;
		foreach (EDZ_QNPCDef n : m_NPCs.NPCs)
		{
			if (n.ID == id)
				return n;
		}
		return null;
	}

	string NPCName(string id)
	{
		if (id == "any")
			return "any quest NPC";
		EDZ_QNPCDef n = FindNPC(id);
		if (n)
			return n.Name;
		if (id == "")
			return "nobody";
		return id;
	}

	bool IsAdmin(string uid)
	{
		return m_Settings.AdminUIDs.Find(uid) >= 0;
	}

	bool IsAdminPlayer(PlayerBase p)
	{
		if (!p || !p.GetIdentity())
			return false;
		return IsAdmin(p.GetIdentity().GetId()) || IsAdmin(p.GetIdentity().GetPlainId());
	}

	// ---------------- NPCs ----------------

	// why an object cannot stand in as a quest giver ("" = it can): besides the mod's own bodies and board, a giver is a
	// static object. Things a player can carry away, creatures and vehicles are refused.
	string GiverRefusal(Object obj)
	{
		if (obj.IsInherited(InventoryItem))
			return "an item a player can pick up";
		if (obj.IsInherited(DayZCreature))
			return "an infected or an animal";
		if (obj.IsInherited(Man))
			return "a character that is not one of the EDZ_QuestNPC bodies";
		if (obj.IsInherited(Transport))
			return "a vehicle";
		return "";
	}

	// the giver at index i of m_NpcObjects is a static object (not a body, not the poster board)
	bool StaticGiverIndex(int i)
	{
		if (i < 0 || i >= m_NpcObjects.Count())
			return false;
		Object so = m_NpcObjects[i];
		return so && !so.IsInherited(EDZ_QuestNPC) && !so.IsInherited(EDZ_QuestBoard);
	}

	// the F prompt (EDZ_ActionReadQuestBoard) asks this on the server before it runs
	override bool IsStaticGiver(Object o)
	{
		if (!o)
			return false;
		return StaticGiverIndex(m_NpcObjects.Find(o));
	}

	// where the static givers stand and what their prompt says: every client gets this with its state
	array<ref EDZ_QGiverSpot> GiverSpots()
	{
		array<ref EDZ_QGiverSpot> spots = new array<ref EDZ_QGiverSpot>;
		for (int gi = 0; gi < m_NpcObjects.Count() && gi < m_NPCs.NPCs.Count(); gi++)
		{
			if (!StaticGiverIndex(gi))
				continue;
			EDZ_QNPCDef gd = m_NPCs.NPCs[gi];
			EDZ_QGiverSpot spot = new EDZ_QGiverSpot;
			spot.Pos = m_NpcObjects[gi].GetPosition();
			string word = gd.Prompt;
			if (word == "")
				word = "Ler";
			spot.Prompt = word;
			if (gd.Name != "")
				spot.Prompt = word + " " + gd.Name;
			spots.Insert(spot);
		}
		return spots;
	}

	// a static giver whose height is left to the mod: the game puts the model's foot on the ground. The heading is set
	// again afterwards, because resting can lean a model with the slope. Returns where its origin now is.
	vector RestOnGround(Object obj, vector orientation)
	{
		obj.PlaceOnSurface();
		obj.SetOrientation(orientation);
		return obj.GetPosition();
	}

	void SpawnNPCs()
	{
		foreach (Object old : m_NpcObjects)
		{
			if (old)
				GetGame().ObjectDelete(old);
		}
		m_NpcObjects.Clear();

		for (int i = 0; i < m_NPCs.NPCs.Count(); i++)
		{
			EDZ_QNPCDef cfg = m_NPCs.NPCs[i];
			vector pos = Snap(cfg.Position);
			// a giver is one of the mod's own bodies, its poster board, or any static object class (0.9.0)
			int flags = ECE_PLACE_ON_SURFACE | ECE_NOLIFETIME;
			if (GetGame().IsKindOf(cfg.ClassName, "Man"))
				flags = flags | ECE_INITAI;
			Object obj = GetGame().CreateObjectEx(cfg.ClassName, pos, flags);
			EDZ_QuestNPC npc = EDZ_QuestNPC.Cast(obj);
			if (!obj)
			{
				Print("[EDZ_Quests] NPC '" + cfg.Name + "': class " + cfg.ClassName + " could not be created (not a class on this server?), not spawned");
				m_NpcObjects.Insert(null);
				continue;
			}
			string refusal = "";
			if (!npc && !obj.IsInherited(EDZ_QuestBoard))
				refusal = GiverRefusal(obj);
			if (refusal != "")
			{
				Print("[EDZ_Quests] NPC '" + cfg.Name + "': class " + cfg.ClassName + " is " + refusal + ", not spawned. A giver is an EDZ_QuestNPC body, EDZ_QuestBoard or a static object");
				GetGame().ObjectDelete(obj);
				m_NpcObjects.Insert(null);
				continue;
			}
			obj.SetPosition(pos);
			obj.SetOrientation(cfg.Orientation);
			// a board or any other static model has its origin at mid-height, not at the foot (our own poster board,
			// Expansion's quest boards, the vanilla notice boards): with the height left to the mod (0) the origin went on
			// the ground and the lower half of the model into it (seen in game 19 Nov). The game rests such a model on the
			// ground itself. A height that is given is kept as it is: it is where the origin belongs.
			if (!npc && cfg.Position[1] == 0)
				pos = RestOnGround(obj, cfg.Orientation);
			obj.SetAllowDamage(false);
			if (!npc && !obj.IsInherited(EDZ_QuestBoard))
				Print("[EDZ_Quests] NPC '" + cfg.Name + "': static object " + cfg.ClassName + " placed as a quest giver");
			cfg.Position = pos;   // snapped height is what voice range and markers use
			m_Dressing = true;
			if (npc)
			{
			foreach (string cls : cfg.Clothing)
			{
				if (!npc.GetInventory().CreateInInventory(cls))
					Print("[EDZ_Quests] NPC '" + cfg.Name + "': could not put on " + cls);
			}
			if (cfg.InHands != "")
			{
				if (!npc.GetHumanInventory().CreateInHands(cfg.InHands))
					Print("[EDZ_Quests] NPC '" + cfg.Name + "': could not give " + cfg.InHands);
			}
			}
			m_Dressing = false;
			m_NpcObjects.Insert(obj);
		}
		ResetNpcRuntime();
	}

	// ---------------- NPC life: facing and emotes ----------------

	void ResetNpcRuntime()
	{
		m_NpcNextIdle.Clear();
		m_NpcEmoteEnd.Clear();
		m_NpcFacing.Clear();
		m_NpcWalkState.Clear();
		m_NpcWalkIdx.Clear();
		m_NpcWalkNext.Clear();
		m_NpcWalkDeadline.Clear();
		m_NpcWalkTarget.Clear();
		float now = GetGame().GetTickTime();
		for (int i = 0; i < m_NpcObjects.Count(); i++)
		{
			m_NpcNextIdle.Insert(now + Math.RandomFloat(5, 20));
			m_NpcEmoteEnd.Insert(0);
			m_NpcFacing.Insert(false);
			m_NpcWalkState.Insert(0);
			m_NpcWalkIdx.Insert(-1);
			m_NpcWalkNext.Insert(now + Math.RandomFloat(3, 10));
			m_NpcWalkDeadline.Insert(0);
			m_NpcWalkTarget.Insert(vector.Zero);
		}
	}

	int NpcIndex(EDZ_QNPCDef npc)
	{
		if (!npc)
			return -1;
		return m_NPCs.NPCs.Find(npc);
	}

	// once a tick: end held poses, face nearby players, play a random idle gesture now and then (only with someone around to see it)
	void UpdateNPCs(float now)
	{
		if (m_NpcNextIdle.Count() != m_NpcObjects.Count())
			ResetNpcRuntime();
		for (int i = 0; i < m_NpcObjects.Count(); i++)
		{
			EDZ_QuestNPC npc = EDZ_QuestNPC.Cast(m_NpcObjects[i]);
			if (!npc)
				continue;
			EDZ_QNPCDef cfg = m_NPCs.NPCs[i];
			if (m_NpcEmoteEnd[i] > 0 && now >= m_NpcEmoteEnd[i])
			{
				m_NpcEmoteEnd[i] = 0;
				npc.EDZ_EndEmote();
			}
			PlayerBase near;
			float nearD = 1000000;
			foreach (string uid, PlayerBase p : m_Online)
			{
				if (!p || !p.GetIdentity() || !p.IsAlive())
					continue;
				float d = vector.Distance(p.GetPosition(), npc.GetPosition());
				if (d < nearD)
				{
					nearD = d;
					near = p;
				}
			}
			bool close = near && cfg.FacePlayer && nearD <= cfg.FaceDistance;
			if (close)
			{
				npc.EDZ_FaceTowards(near.GetPosition());
				m_NpcFacing[i] = true;
			}
			else if (m_NpcFacing[i] && (!near || nearD > cfg.FaceDistance * 1.5))
			{
				m_NpcFacing[i] = false;
				if (!IsWalker(cfg))
					npc.EDZ_FaceYaw(cfg.Orientation[0]);
			}
			bool nearby = near && nearD <= cfg.FaceDistance;
			bool walking = UpdateWalk(i, npc, cfg, now, nearby);
			if (!m_Settings.EnableEmotes || cfg.IdleEmotes.Count() == 0 || now < m_NpcNextIdle[i])
				continue;
			m_NpcNextIdle[i] = now + cfg.IdleEverySeconds * Math.RandomFloat(0.6, 1.4);
			if (close || walking || !near || nearD > m_Settings.NpcAwakeDistance || npc.EDZ_IsEmoting())
				continue;
			string pick = cfg.IdleEmotes[Math.RandomInt(0, cfg.IdleEmotes.Count())];
			StartNpcEmote(i, pick, cfg.IdleHoldSeconds);
		}
	}

	bool IsWalker(EDZ_QNPCDef cfg)
	{
		return cfg.Route.Count() > 0 || cfg.ZoneRadius > 0;
	}

	// somebody has this NPC's menu open (stale entries drop out after a minute or when the player leaves)
	bool Engaged(int i, float now)
	{
		TStringArray uids = m_EngagedNpc.GetKeyArray();
		foreach (string uid : uids)
		{
			if (m_EngagedNpc.Get(uid) != i)
				continue;
			float at;
			m_EngagedAt.Find(uid, at);
			PlayerBase p;
			if (now - at > 60 || !m_Online.Find(uid, p) || !p)
			{
				m_EngagedNpc.Remove(uid);
				m_EngagedAt.Remove(uid);
				continue;
			}
			return true;
		}
		return false;
	}

	void Engage(PlayerBase player, EDZ_QNPCDef npc)
	{
		if (!player || !player.GetIdentity())
			return;
		int i = NpcIndex(npc);
		if (i < 0)
			return;
		m_EngagedNpc.Set(player.GetIdentity().GetId(), i);
		m_EngagedAt.Set(player.GetIdentity().GetId(), GetGame().GetTickTime());
	}

	void Disengage(string uid)
	{
		m_EngagedNpc.Remove(uid);
		m_EngagedAt.Remove(uid);
	}

	// route / zone walking, once a tick: start the next leg, notice the arrival, pause while a player is close or
	// has the menu open, play the task gesture during the dwell. Returns true while the NPC is on the move.
	bool UpdateWalk(int i, EDZ_QuestNPC npc, EDZ_QNPCDef cfg, float now, bool close)
	{
		if (i >= m_NpcWalkState.Count())
			return false;
		if (!IsWalker(cfg) && m_NpcWalkState[i] != 1)
			return false;
		bool paused = close || Engaged(i, now);
		if (m_NpcWalkState[i] == 1)
		{
			vector here = npc.GetPosition();
			vector tgt = m_NpcWalkTarget[i];
			here[1] = 0;
			tgt[1] = 0;
			float left = vector.Distance(here, tgt);
			if (paused || left < 1.0 || now > m_NpcWalkDeadline[i])
			{
				npc.EDZ_StopWalking();
				m_NpcWalkState[i] = 0;
				// the spot just reached (before the index advances) picks its own pause and gesture when RouteDwell /
				// RouteEmotes have an entry for it; otherwise the NPC's DwellSeconds and TaskEmote apply
				int arrived = -1;
				if (left < 1.0 && cfg.Route.Count() > 0)
					arrived = m_NpcWalkIdx[i];
				float baseDwell = cfg.DwellSeconds;
				if (arrived >= 0 && arrived < cfg.RouteDwell.Count() && cfg.RouteDwell[arrived] > 0)
					baseDwell = cfg.RouteDwell[arrived];
				string gesture = cfg.TaskEmote;
				if (arrived >= 0 && arrived < cfg.RouteEmotes.Count() && cfg.RouteEmotes[arrived] != "")
					gesture = cfg.RouteEmotes[arrived];
				if (gesture == "none" || gesture == "-")
					gesture = "";
				float dwell = baseDwell * Math.RandomFloat(0.7, 1.3);
				if (paused)
					dwell = 3;
				if (dwell < 2)
					dwell = 2;
				m_NpcWalkNext[i] = now + dwell;
				if (arrived >= 0)
				{
					m_NpcWalkIdx[i] = arrived + 1;   // arrived: the next leg heads for the next point
					if (m_NpcWalkIdx[i] >= cfg.Route.Count())
						m_NpcWalkIdx[i] = 0;
				}
				if (!paused && left < 1.0 && gesture != "" && m_Settings.EnableEmotes && IsWalker(cfg))
					StartNpcEmote(i, gesture, Math.Max(2.0, dwell - 2));
				return false;
			}
			return true;
		}
		if (paused || now < m_NpcWalkNext[i] || npc.EDZ_IsEmoting())
			return false;
		vector next;
		if (cfg.Route.Count() > 0)
		{
			int idx = m_NpcWalkIdx[i];
			if (idx < 0 || idx >= cfg.Route.Count())
				idx = 0;
			m_NpcWalkIdx[i] = idx;   // an interrupted leg resumes towards the same point
			next = cfg.Route[idx];
		}
		else
		{
			float ang = Math.RandomFloat(0, Math.PI2);
			float dist = Math.RandomFloat(2, cfg.ZoneRadius);
			next = cfg.Position + Vector(Math.Cos(ang) * dist, 0, Math.Sin(ang) * dist);
		}
		return StartLeg(i, npc, cfg, next, now);
	}

	bool StartLeg(int i, EDZ_QuestNPC npc, EDZ_QNPCDef cfg, vector next, float now)
	{
		next = Snap(next);
		vector from = npc.GetPosition();
		from[1] = 0;
		vector flat = next;
		flat[1] = 0;
		float d = vector.Distance(from, flat);
		if (d < 1.5)
		{
			m_NpcWalkNext[i] = now + 2;
			return false;
		}
		int spd = cfg.WalkSpeed;
		if (spd < 1)
			spd = 1;
		if (spd > 2)
			spd = 2;
		m_NpcWalkTarget[i] = next;
		m_NpcWalkDeadline[i] = now + d + 15;
		m_NpcWalkState[i] = 1;
		npc.EDZ_WalkTo(next, spd);
		return true;
	}

	// plays a named emote on an NPC (quest events, greeting, admin); hold = seconds for held poses, 0 = default
	void NpcEmote(EDZ_QNPCDef cfg, string name, float hold)
	{
		if (!cfg || name == "" || !m_Settings.EnableEmotes)
			return;
		StartNpcEmote(NpcIndex(cfg), name, hold);
	}

	void StartNpcEmote(int i, string name, float hold)
	{
		if (i < 0 || i >= m_NpcObjects.Count())
			return;
		EDZ_QuestNPC npc = EDZ_QuestNPC.Cast(m_NpcObjects[i]);
		if (!npc)
			return;
		EDZ_QEmote e = EDZ_QEmotes.Find(name);
		if (!e)
		{
			Print("[EDZ_Quests] unknown emote '" + name + "' (known: " + EDZ_QEmotes.Names() + ")");
			return;
		}
		if (npc.EDZ_IsEmoting())
		{
			// end the running one and come back once the animation has blended out
			npc.EDZ_EndEmote();
			m_NpcEmoteEnd[i] = 0;
			GetGame().GetCallQueue(CALL_CATEGORY_SYSTEM).CallLater(this.StartNpcEmoteLater, 600, false, i, name, hold);
			return;
		}
		if (!npc.EDZ_PlayEmote(e))
			return;
		if (e.Loops)
		{
			if (hold <= 0)
				hold = 3.0;
			m_NpcEmoteEnd[i] = GetGame().GetTickTime() + hold;
		}
		else if (e.FullBody)
			m_NpcEmoteEnd[i] = GetGame().GetTickTime() + 8.0;   // one-shot full-body gesture: ended so the item in hands comes back
		else
			m_NpcEmoteEnd[i] = 0;
	}

	void StartNpcEmoteLater(int i, string name, float hold)
	{
		if (i < 0 || i >= m_NpcObjects.Count())
			return;
		EDZ_QuestNPC later = EDZ_QuestNPC.Cast(m_NpcObjects[i]);
		if (later && !later.EDZ_IsEmoting())
			StartNpcEmote(i, name, hold);
	}

	// menu opened: turn to the player and greet
	void NpcGreet(EDZ_QNPCDef cfg, PlayerBase player)
	{
		int i = NpcIndex(cfg);
		if (i < 0 || i >= m_NpcObjects.Count() || !player)
			return;
		EDZ_QuestNPC gn = EDZ_QuestNPC.Cast(m_NpcObjects[i]);
		if (!gn)
			return;
		gn.EDZ_FaceTowards(player.GetPosition());
		if (i < m_NpcFacing.Count())
			m_NpcFacing[i] = true;
		NpcEmote(cfg, cfg.GreetEmote, 2.5);
	}

	EDZ_QNPCDef NearestNPC(vector pos)
	{
		EDZ_QNPCDef best;
		float bestDist = m_Settings.NpcTalkDistance * 1.5;
		for (int i = 0; i < m_NpcObjects.Count(); i++)
		{
			Object npc = m_NpcObjects[i];
			if (!npc)
				continue;
			float d = vector.Distance(npc.GetPosition(), pos);
			if (d < bestDist)
			{
				bestDist = d;
				best = m_NPCs.NPCs[i];
			}
		}
		return best;
	}

	// ---------------- world: stashes, object sets, vehicle rewards ----------------

	string StashKey(string uid, string questId, int index)
	{
		return uid + "|" + questId + "|" + index.ToString();
	}

	// every active stash objective of this player gets its container in the world (also after a restart or reconnect)
	void EnsureStashes(PlayerBase player, EDZ_QPlayerData pd)
	{
		if (!player || !pd)
			return;
		foreach (EDZ_QActive act : pd.Active)
		{
			EDZ_QQuestDef q = FindQuest(act.QuestID);
			if (!q)
				continue;
			for (int i = 0; i < q.Objectives.Count(); i++)
			{
				EDZ_QObjectiveDef o = q.Objectives[i];
				if (o.Type != EDZ_QConst.OBJ_STASH || act.Objectives[i].Done || !IsObjectiveActive(q, act, i))
					continue;
				string key = StashKey(pd.UID, q.ID, i);
				Object existing;
				if (m_Stashes.Find(key, existing) && existing)
					continue;
				SpawnStash(player, pd, q, act, i, key);
			}
		}
	}

	void SpawnStash(PlayerBase player, EDZ_QPlayerData pd, EDZ_QQuestDef q, EDZ_QActive act, int i, string key)
	{
		EDZ_QObjectiveDef o = q.Objectives[i];
		EDZ_QObjectiveProgress pr = act.Objectives[i];
		if (pr.StashPos == vector.Zero)
		{
			if (o.Positions.Count() > 0)
				pr.StashPos = o.Positions[Math.RandomInt(0, o.Positions.Count())];
			else
				pr.StashPos = o.Position;
			if (pr.StashPos != vector.Zero)
				pr.StashPos = Snap(pr.StashPos);
			MarkDirty(pd.UID);
		}
		if (pr.StashPos == vector.Zero)
		{
			Print("[EDZ_Quests] stash objective " + i.ToString() + " of " + q.ID + " has no Positions");
			return;
		}
		string container = "UndergroundStash";
		if (o.Classes.Count() > 0 && o.Classes[0] != "")
			container = o.Classes[0];
		// after a restart the persisted container is still standing there: adopt it instead of placing a second one
		array<Object> nearObjs = new array<Object>;
		array<CargoBase> nearProxy = new array<CargoBase>;
		GetGame().GetObjectsAtPosition3D(pr.StashPos, 2.0, nearObjs, nearProxy);
		foreach (Object no : nearObjs)
		{
			if (no && no.GetType() == container)
			{
				m_Stashes.Set(key, no);
				Print("[EDZ_Quests] adopted the existing stash container for " + q.ID + " objective " + i.ToString());
				return;
			}
		}
		Object obj = GetGame().CreateObjectEx(container, pr.StashPos, ECE_PLACE_ON_SURFACE | ECE_CREATEPHYSICS);
		if (!obj)
		{
			Print("[EDZ_Quests] could not spawn stash container " + container + " for " + q.ID);
			return;
		}
		EntityAI holder = EntityAI.Cast(obj);
		if (holder && container == "UndergroundStash")
		{
			// a buried stash holds one item: a sea chest with the loot inside
			EntityAI chest = holder.GetInventory().CreateInInventory("SeaChest");
			if (chest)
				holder = chest;
		}
		if (holder)
		{
			foreach (EDZ_QItem li : o.Loot)
			{
				EntityAI e = holder.GetInventory().CreateInInventory(li.ClassName);
				// the chest of a buried stash lies in the stash's cargo, and the game takes nothing into a container
				// inside a container that way: every item was refused and the chest came up empty. This call it accepts.
				if (!e)
					e = holder.GetInventory().CreateEntityInCargo(li.ClassName);
				if (!e)
				{
					Print("[EDZ_Quests] stash loot " + li.ClassName + " did not fit in " + container);
					continue;
				}
				ItemBase ib = ItemBase.Cast(e);
				if (ib && li.Quantity > 1 && ib.HasQuantity())
					ib.SetQuantity(li.Quantity);
				DressItem(e, li, null, 1);
			}
		}
		m_Stashes.Set(key, obj);
	}

	// a dig-out on one of our buried stashes completes that objective
	bool OnStashAction(PlayerBase player, string actionName, Object target)
	{
		if (!target || actionName != "ActionDigOutStash")
			return false;
		EDZ_QPlayerData pd = GetData(player);
		if (!pd)
			return false;
		foreach (EDZ_QActive act : pd.Active)
		{
			EDZ_QQuestDef q = FindQuest(act.QuestID);
			if (!q)
				continue;
			for (int i = 0; i < q.Objectives.Count(); i++)
			{
				if (q.Objectives[i].Type != EDZ_QConst.OBJ_STASH || act.Objectives[i].Done)
					continue;
				string key = StashKey(pd.UID, q.ID, i);
				Object s;
				if (m_Stashes.Find(key, s) && s == target)
				{
					m_Stashes.Remove(key);
					Advance(player, pd, q, act, i, q.Objectives[i].Count);
					return true;
				}
			}
		}
		return false;
	}

	// crates and chests count as found when the player stands at them (buried stashes need the dig-out)
	void TickStashes(PlayerBase player, EDZ_QPlayerData pd)
	{
		if (m_Stashes.Count() == 0)
			return;
		foreach (EDZ_QActive act : pd.Active)
		{
			EDZ_QQuestDef q = FindQuest(act.QuestID);
			if (!q)
				continue;
			for (int i = 0; i < q.Objectives.Count(); i++)
			{
				EDZ_QObjectiveDef o = q.Objectives[i];
				if (o.Type != EDZ_QConst.OBJ_STASH || act.Objectives[i].Done || !IsObjectiveActive(q, act, i))
					continue;
				string key = StashKey(pd.UID, q.ID, i);
				Object s;
				if (!m_Stashes.Find(key, s) || !s)
					continue;
				if (s.IsInherited(UndergroundStash))
					continue;
				float r = o.Radius;
				if (r <= 0)
					r = 3;
				if (vector.Distance(player.GetPosition(), s.GetPosition()) <= r)
				{
					m_Stashes.Remove(key);
					Advance(player, pd, q, act, i, o.Count);
					return;
				}
			}
		}
	}

	// the quest ended: forget its stashes; deleteObjects takes the containers away too (abandon / fail)
	void RemoveStashes(string uid, string questId, bool deleteObjects)
	{
		TStringArray keys = m_Stashes.GetKeyArray();
		string prefix = uid + "|" + questId + "|";
		foreach (string key : keys)
		{
			if (key.IndexOf(prefix) != 0)
				continue;
			Object s = m_Stashes.Get(key);
			if (s && deleteObjects)
				GetGame().ObjectDelete(s);
			m_Stashes.Remove(key);
		}
	}

	// ObjectSets\<name>.json (DayZ Editor JSON export), .dze when it is the old text save (same JSON), or .map
	// (Expansion object spawner lines: Class|x y z|yaw pitch roll[|scale]). The name may carry its extension.
	EDZ_QEditorFile LoadObjectSet(string name)
	{
		string base = EDZ_QConst.DIR_OBJECTSETS + "/" + name;
		string lower = EDZ_QUtil.Lower(name);
		TStringArray exts = new TStringArray;
		exts.Insert(".json");
		exts.Insert(".dze");
		exts.Insert(".map");
		string path = "";
		foreach (string ext : exts)
		{
			if (lower.Length() > ext.Length() && lower.Substring(lower.Length() - ext.Length(), ext.Length()) == ext)
			{
				if (FileExist(base))
					path = base;
			}
			else if (FileExist(base + ext))
			{
				path = base + ext;
			}
			if (path != "")
				break;
		}
		if (path == "")
		{
			Print("[EDZ_Quests] object set " + name + " not found: " + base + " (.json, .map or text .dze)");
			return null;
		}
		string lp = EDZ_QUtil.Lower(path);
		if (lp.Substring(lp.Length() - 4, 4) == ".map")
			return LoadObjectSetMap(name, path);
		if (!IsTextExport(path))
		{
			Print("[EDZ_Quests] object set " + name + ": " + path + " is a binary DayZ Editor save, not readable here. Open it in the Editor and export it as JSON (or as an Expansion .map)");
			return null;
		}
		EDZ_QEditorFile f = new EDZ_QEditorFile;
		if (!EDZ_QJson<EDZ_QEditorFile>.LoadFile(path, f))
		{
			Print("[EDZ_Quests] object set " + name + " could not be read");
			return null;
		}
		return f;
	}

	// the first non-empty line of a text export is "{", "[" or a // comment; the Editor's binary .dze starts with its own header
	bool IsTextExport(string path)
	{
		FileHandle fh = OpenFile(path, FileMode.READ);
		if (!fh)
			return false;
		string line;
		int looked = 0;
		bool text = false;
		while (looked < 5 && FGets(fh, line) >= 0)
		{
			looked++;
			string s = line.Trim();
			if (s.Length() >= 3 && s.Get(0).ToAscii() == 239 && s.Get(1).ToAscii() == 187 && s.Get(2).ToAscii() == 191)
				s = s.Substring(3, s.Length() - 3).Trim();
			if (s == "")
				continue;
			string c = s.Get(0);
			text = (c == "{" || c == "[" || s.IndexOf("//") == 0);
			break;
		}
		CloseFile(fh);
		return text;
	}

	// Expansion object spawner / DayZ Editor ".map" export: one object per line, Class|x y z|yaw pitch roll, optional
	// fourth field (a scale when numeric; Expansion's true/false flag is ignored); blank lines and // or # comments skipped
	EDZ_QEditorFile LoadObjectSetMap(string name, string path)
	{
		FileHandle fh = OpenFile(path, FileMode.READ);
		if (!fh)
		{
			Print("[EDZ_Quests] object set " + name + ": cannot open " + path);
			return null;
		}
		EDZ_QEditorFile f = new EDZ_QEditorFile;
		string line;
		int bad = 0;
		while (FGets(fh, line) >= 0)
		{
			string s = line.Trim();
			if (s == "" || s.IndexOf("//") == 0 || s.IndexOf("#") == 0)
				continue;
			if (s.Substring(s.Length() - 1, 1) == ";")
				s = s.Substring(0, s.Length() - 1);
			TStringArray tok = new TStringArray;
			s.Split("|", tok);
			if (tok.Count() < 3 || tok[0].Trim() == "")
			{
				bad++;
				continue;
			}
			EDZ_QEditorObject eo = new EDZ_QEditorObject;
			eo.Type = tok[0].Trim();
			eo.Position = tok[1].Trim().ToVector();
			eo.Orientation = tok[2].Trim().ToVector();
			if (tok.Count() > 3)
			{
				float sc = tok[3].Trim().ToFloat();
				if (sc > 0)
					eo.Scale = sc;
			}
			f.EditorObjects.Insert(eo);
		}
		CloseFile(fh);
		if (bad > 0)
			Print("[EDZ_Quests] object set " + name + ": " + bad.ToString() + " line(s) skipped, expected Class|x y z|yaw pitch roll");
		return f;
	}

	// DayZ Editor export: spawned the way the editor loader does it
	void SpawnObjectSet(string name)
	{
		if (name == "" || m_ObjectSets.Contains(name))
			return;
		array<Object> spawned = new array<Object>;
		m_ObjectSets.Set(name, spawned);   // kept even when empty so a missing file is reported once
		EDZ_QEditorFile f = LoadObjectSet(name);
		if (!f)
			return;
		foreach (EDZ_QEditorObject eo : f.EditorObjects)
		{
			if (eo.Type == "")
				continue;
			Object obj = GetGame().CreateObjectEx(eo.Type, eo.Position, ECE_SETUP | ECE_UPDATEPATHGRAPH | ECE_CREATEPHYSICS | ECE_NOLIFETIME);
			if (!obj)
			{
				Print("[EDZ_Quests] object set " + name + ": could not spawn " + eo.Type);
				continue;
			}
			obj.SetPosition(eo.Position);
			obj.SetOrientation(eo.Orientation);
			obj.SetOrientation(obj.GetOrientation());
			if (eo.Scale > 0 && eo.Scale != 1)
				obj.SetScale(eo.Scale);
			obj.SetFlags(EntityFlags.STATIC, false);
			obj.Update();
			spawned.Insert(obj);
		}
		Print("[EDZ_Quests] object set " + name + ": " + spawned.Count().ToString() + " objects");
	}

	void RemoveObjectSet(string name)
	{
		array<Object> spawned;
		if (!m_ObjectSets.Find(name, spawned))
			return;
		foreach (Object o : spawned)
		{
			if (o)
				GetGame().ObjectDelete(o);
		}
		m_ObjectSets.Remove(name);
		Print("[EDZ_Quests] object set " + name + " removed");
	}

	// the sets that should exist now: the static ones from Settings plus those of every quest or objective somebody online has active
	void RecountObjectSets()
	{
		TStringArray wanted = new TStringArray;
		foreach (string sn : m_Settings.StaticObjectSets)
		{
			if (sn != "" && wanted.Find(sn) < 0)
				wanted.Insert(sn);
		}
		foreach (string uid, PlayerBase p : m_Online)
		{
			EDZ_QPlayerData pd;
			if (!m_Players.Find(uid, pd))
				continue;
			foreach (EDZ_QActive act : pd.Active)
			{
				EDZ_QQuestDef q = FindQuest(act.QuestID);
				if (!q)
					continue;
				if (q.ObjectSet != "" && wanted.Find(q.ObjectSet) < 0)
					wanted.Insert(q.ObjectSet);
				for (int i = 0; i < q.Objectives.Count(); i++)
				{
					string os = q.Objectives[i].ObjectSet;
					if (os != "" && !act.Objectives[i].Done && IsObjectiveActive(q, act, i) && wanted.Find(os) < 0)
						wanted.Insert(os);
				}
			}
		}
		TStringArray have = m_ObjectSets.GetKeyArray();
		foreach (string h : have)
		{
			if (wanted.Find(h) < 0)
			{
				string why = "";
				foreach (string wn : wanted)
					why += wn + " ";
				Print("[EDZ_Quests] object set " + h + " no longer wanted (wanted: " + why + "| online: " + m_Online.Count().ToString() + ")");
				RemoveObjectSet(h);
			}
		}
		foreach (string w : wanted)
		{
			if (!m_ObjectSets.Contains(w))
				SpawnObjectSet(w);
		}
	}

	void ClearObjectSets()
	{
		TStringArray have = m_ObjectSets.GetKeyArray();
		foreach (string h : have)
			RemoveObjectSet(h);
	}

	bool IsVehicleClass(string cls)
	{
		return GetGame().IsKindOf(cls, "Transport");
	}

	// a vehicle reward stands at the NPC's VehicleSpawn, fuelled, with its Attachments on; false = no spot or spot taken
	bool SpawnVehicleReward(PlayerBase player, EDZ_QNPCDef npc, EDZ_QItem item)
	{
		if (!npc || npc.VehicleSpawn == vector.Zero)
			return false;
		vector pos = Snap(npc.VehicleSpawn);
		array<Object> near = new array<Object>;
		array<CargoBase> proxy = new array<CargoBase>;
		GetGame().GetObjectsAtPosition3D(pos, 4, near, proxy);
		foreach (Object n : near)
		{
			if (n.IsInherited(Transport))
				return false;
		}
		Object obj = GetGame().CreateObjectEx(item.ClassName, pos, ECE_PLACE_ON_SURFACE | ECE_CREATEPHYSICS | ECE_SETUP);
		if (!obj)
		{
			Print("[EDZ_Quests] could not spawn vehicle reward " + item.ClassName);
			return false;
		}
		obj.SetPosition(pos);
		obj.SetOrientation(npc.VehicleSpawnOrientation);
		obj.Update();
		Print("[EDZ_Quests] vehicle " + item.ClassName + " placed at " + obj.GetPosition().ToString() + " (spot " + pos.ToString() + ")");
		EntityAI v = EntityAI.Cast(obj);
		if (v)
			DressItem(v, item, null, 1);
		CarScript car = CarScript.Cast(obj);
		if (car)
		{
			car.Fill(CarFluid.FUEL, car.GetFluidCapacity(CarFluid.FUEL));
			car.Fill(CarFluid.OIL, car.GetFluidCapacity(CarFluid.OIL));
			car.Fill(CarFluid.COOLANT, car.GetFluidCapacity(CarFluid.COOLANT));
			car.Fill(CarFluid.BRAKE, car.GetFluidCapacity(CarFluid.BRAKE));
		}
		Notify(player, "Reward", EDZ_QUtil.DisplayName(item.ClassName) + " está aguardando ao lado de " + npc.Name + ".");
		Print("[EDZ_Quests] vehicle reward " + item.ClassName + " for " + player.GetIdentity().GetName() + " at " + npc.Name);
		return true;
	}

	// ---------------- spawn objectives: the server spawns the targets, only kills of exactly those count ----------------

	// every active spawn objective of this player has its targets in the world (missing ones are spawned: first time,
	// after a restart, after a reconnect); kills already made are not spawned again
	void EnsureSpawns(PlayerBase player, EDZ_QPlayerData pd)
	{
		if (!player || !pd)
			return;
		foreach (EDZ_QActive act : pd.Active)
		{
			EDZ_QQuestDef q = FindQuest(act.QuestID);
			if (!q)
				continue;
			for (int i = 0; i < q.Objectives.Count(); i++)
			{
				EDZ_QObjectiveDef o = q.Objectives[i];
				if (o.Type != EDZ_QConst.OBJ_SPAWN || act.Objectives[i].Done || !IsObjectiveActive(q, act, i))
					continue;
				if (o.Classes.Count() == 0 || !o.HasPosition())
					continue;
				string key = StashKey(pd.UID, q.ID, i);
				if (o.Shared)
					key = StashKey("shared", q.ID, i);
				array<Object> alive;
				if (!m_Spawns.Find(key, alive))
				{
					alive = new array<Object>;
					m_Spawns.Set(key, alive);
				}
				for (int a = alive.Count() - 1; a >= 0; a--)
				{
					if (!alive[a])
						alive.Remove(a);
				}
				int need = o.Count - act.Objectives[i].Count - alive.Count();
				if (o.Shared)
					need = SharedRemaining(q.ID, i, o.Count) - alive.Count();   // the most anyone online still needs
				if (need <= 0)
					continue;
				if (!m_SpawnFail)
					m_SpawnFail = new map<string, float>;
				float failAt;
				if (m_SpawnFail.Find(key, failAt) && GetGame().GetTickTime() - failAt < 60)
					continue;   // a class that cannot spawn is retried once a minute, not every tick
				if (!m_SpawnAt)
				{
					m_SpawnAt = new map<string, float>;
					m_SpawnProgress = new map<string, int>;
					m_SpawnWipes = new map<string, int>;
					m_SpawnHold = new map<string, float>;
				}
				float now = GetGame().GetTickTime();
				float holdUntil;
				if (m_SpawnHold.Find(key, holdUntil))
				{
					if (now < holdUntil)
						continue;
					m_SpawnHold.Remove(key);
				}
				// kills counted so far: when fresh targets are gone again within seconds and this has not moved,
				// something other than a player removes them
				int progress = act.Objectives[i].Count;
				if (o.Shared)
					progress = o.Count - SharedRemaining(q.ID, i, o.Count);
				float spawnedAt;
				int progressThen;
				int wipes = 0;
				if (m_SpawnAt.Find(key, spawnedAt) && m_SpawnProgress.Find(key, progressThen))
				{
					if (now - spawnedAt < SPAWN_WIPE_SECONDS && progressThen == progress)
					{
						m_SpawnWipes.Find(key, wipes);
						wipes++;
					}
				}
				m_SpawnWipes.Set(key, wipes);
				if (wipes >= SPAWN_WIPE_LIMIT)
				{
					m_SpawnWipes.Set(key, 0);
					m_SpawnHold.Set(key, now + SPAWN_HOLD_SECONDS);
					int objectiveNo = i + 1;
					Print("[EDZ_Quests] WARNING quest " + q.ID + " objective " + objectiveNo.ToString() + ": what is spawned at " + o.Position.ToString() + " is gone within seconds, " + SPAWN_WIPE_LIMIT.ToString() + " times running, without a kill. The spot is probably inside a safe zone. Spawning there is paused for " + SPAWN_HOLD_SECONDS.ToString() + " s. Move the objective's Position outside the zone.");
					Notify(player, q.Name, "Os alvos não sobrevivem no local. Pode ser uma zona segura: avise um administrador.");
					continue;
				}
				int spawnedNow = 0;
				for (int n = 0; n < need; n++)
				{
					string cls = o.Classes[Math.RandomInt(0, o.Classes.Count())];
					Object e = SpawnOne(o, cls);
					if (!e)
						continue;
					alive.Insert(e);
					spawnedNow++;
				}
				if (spawnedNow > 0)
				{
					m_SpawnAt.Set(key, now);
					m_SpawnProgress.Set(key, progress);
					m_SpawnFail.Remove(key);
					Print("[EDZ_Quests] spawned " + spawnedNow.ToString() + " for " + q.ID + " objective " + i.ToString() + " (" + pd.Name + ")");
				}
				else
					m_SpawnFail.Set(key, GetGame().GetTickTime());
			}
		}
	}

	// shared spawn: how many kills the online player furthest behind still needs on this objective
	int SharedRemaining(string questId, int idx, int total)
	{
		int most = 0;
		foreach (string uid, PlayerBase p : m_Online)
		{
			EDZ_QPlayerData pd;
			if (!p || !m_Players.Find(uid, pd))
				continue;
			EDZ_QActive act = pd.FindActive(questId);
			if (!act || idx >= act.Objectives.Count() || act.Objectives[idx].Done)
				continue;
			int left = total - act.Objectives[idx].Count;
			if (left > most)
				most = left;
		}
		return most;
	}

	Object SpawnOne(EDZ_QObjectiveDef o, string cls)
	{
		float r = o.Radius;
		if (r < 5)
			r = 5;
		float ang = Math.RandomFloat(0, Math.PI2);
		float dist = Math.RandomFloat(2, r);
		vector pos = o.Position + Vector(Math.Cos(ang) * dist, 0, Math.Sin(ang) * dist);
		pos = Snap(pos);
		if (cls.IndexOf("eai:") == 0)
		{
#ifdef EXPANSIONMODAI
			return SpawnEAI(cls.Substring(4, cls.Length() - 4), pos, o.Loadout, o.Faction);
#else
			Print("[EDZ_Quests] " + cls + " needs Expansion AI on the server, skipped");
			return null;
#endif
		}
		Object obj = GetGame().CreateObjectEx(cls, pos, ECE_PLACE_ON_SURFACE | ECE_INITAI);
		if (!obj)
			Print("[EDZ_Quests] could not spawn " + cls);
		return obj;
	}

#ifdef EXPANSIONMODAI
	// Expansion AI soldier: own group, faction and loadout, told to hold where it stands (same calls as EDZ_Ambient)
	Object SpawnEAI(string cls, vector pos, string loadout, string faction)
	{
		Object obj = ExpansionGame.CreateObjectSafe(cls, pos);
		eAIBase ai;
		if (!Class.CastTo(ai, obj))
		{
			Print("[EDZ_Quests] " + cls + " is not an Expansion AI unit, skipped");
			if (obj)
				GetGame().ObjectDelete(obj);
			return null;
		}
		ai.SetPosition(pos);
		ai.Update();
		if (loadout != "")
			ExpansionHumanLoadout.Apply(ai, loadout, false);
		eAIGroup group = ai.GetGroup();
		if (group)
		{
			if (faction != "")
			{
				eAIFaction f = eAIFaction.Create(faction);
				if (f && group.GetFaction().Type() != f.Type())
					group.SetFaction(f);
			}
			group.ClearWaypoints();
			group.AddWaypoint(pos);
			group.SetWaypointBehaviour(eAIWaypointBehavior.HALT);
		}
		return ai;
	}
#endif

	// one of the spawned targets died: a player kill moves the owner's objective on; any other death (fell, burned,
	// despawned by something else) is replaced by EnsureSpawns on the next tick
	bool OnSpawnedKilled(Object victim, Object killer)
	{
		if (!victim || m_Spawns.Count() == 0)
			return false;
		TStringArray keys = m_Spawns.GetKeyArray();
		foreach (string key : keys)
		{
			array<Object> alive = m_Spawns.Get(key);
			int at = alive.Find(victim);
			if (at < 0)
				continue;
			alive.Remove(at);
			PlayerBase kp = KillerPlayer(killer);
			if (!kp || !kp.GetIdentity())
			{
				Print("[EDZ_Quests] spawned target " + victim.GetType() + " died without a player kill, will be replaced");
				return true;
			}
			TStringArray parts = new TStringArray;
			key.Split("|", parts);
			if (parts.Count() < 3)
				return true;
			string uid = parts[0];
			int idx = parts[2].ToInt();
			if (uid == "shared")
			{
				int sk = 0;
				m_SharedKills.Find(key, sk);
				m_SharedKills.Set(key, sk + 1);
				CreditShared(parts[1], idx, victim.GetPosition());
				return true;
			}
			PlayerBase owner;
			EDZ_QPlayerData pd;
			if (!m_Online.Find(uid, owner) || !m_Players.Find(uid, pd) || !owner)
				return true;
			EDZ_QActive act = pd.FindActive(parts[1]);
			EDZ_QQuestDef q = FindQuest(parts[1]);
			if (!act || !q || idx < 0 || idx >= q.Objectives.Count() || act.Objectives[idx].Done)
				return true;
			Advance(owner, pd, q, act, idx, 1);
			return true;
		}
		return false;
	}

	// a shared set lost a unit to a player: everyone with that objective active near the spot moves on
	void CreditShared(string questId, int idx, vector where)
	{
		EDZ_QQuestDef q = FindQuest(questId);
		if (!q || idx < 0 || idx >= q.Objectives.Count())
			return;
		EDZ_QObjectiveDef o = q.Objectives[idx];
		foreach (string uid, PlayerBase p : m_Online)
		{
			if (!p || !p.GetIdentity() || !p.IsAlive())
				continue;
			EDZ_QPlayerData pd;
			if (!m_Players.Find(uid, pd))
				continue;
			EDZ_QActive act = pd.FindActive(questId);
			if (!act || act.Objectives[idx].Done || !IsObjectiveActive(q, act, idx))
				continue;
			if (vector.Distance(p.GetPosition(), o.Position) > o.Radius + 30)
				continue;
			Advance(p, pd, q, act, idx, 1);
		}
	}

	// shared sets nobody online needs any more go away
	void SweepSharedSpawns()
	{
		TStringArray keys = m_Spawns.GetKeyArray();
		foreach (string key : keys)
		{
			if (key.IndexOf("shared|") != 0)
				continue;
			TStringArray parts = new TStringArray;
			key.Split("|", parts);
			if (parts.Count() < 3)
				continue;
			string questId = parts[1];
			int idx = parts[2].ToInt();
			EDZ_QQuestDef q = FindQuest(questId);
			bool wanted = false;
			if (q && idx >= 0 && idx < q.Objectives.Count())
			{
				foreach (string uid, PlayerBase p : m_Online)
				{
					EDZ_QPlayerData pd;
					if (!p || !m_Players.Find(uid, pd))
						continue;
					EDZ_QActive act = pd.FindActive(questId);
					if (act && !act.Objectives[idx].Done && IsObjectiveActive(q, act, idx))
					{
						wanted = true;
						break;
					}
				}
			}
			if (wanted)
				continue;
			array<Object> alive = m_Spawns.Get(key);
			foreach (Object e : alive)
			{
				if (e)
					GetGame().ObjectDelete(e);
			}
			m_Spawns.Remove(key);
			m_SharedKills.Remove(key);
		}
	}

	// the quest ended: whatever is still alive goes away
	void RemoveSpawns(string uid, string questId)
	{
		SweepSharedSpawns();
		TStringArray keys = m_Spawns.GetKeyArray();
		string prefix = uid + "|" + questId + "|";
		foreach (string key : keys)
		{
			if (key.IndexOf(prefix) != 0)
				continue;
			array<Object> alive = m_Spawns.Get(key);
			foreach (Object e : alive)
			{
				if (e)
					GetGame().ObjectDelete(e);
			}
			m_Spawns.Remove(key);
		}
	}

	// player left: nothing of theirs stays behind
	void RemoveAllSpawnsOf(string uid)
	{
		Disengage(uid);
		m_ActionLog.RemoveItem(uid);
		SweepSharedSpawns();
		TStringArray keys = m_Spawns.GetKeyArray();
		foreach (string key : keys)
		{
			if (key.IndexOf(uid + "|") != 0)
				continue;
			array<Object> alive = m_Spawns.Get(key);
			foreach (Object e : alive)
			{
				if (e)
					GetGame().ObjectDelete(e);
			}
			m_Spawns.Remove(key);
		}
	}

	// ---------------- player files ----------------

	string PlayerFile(string uid)
	{
		return EDZ_QConst.DIR_PLAYERS + "/" + uid + ".json";
	}

	EDZ_QPlayerData LoadPlayer(string uid, string name)
	{
		EDZ_QPlayerData pd;
		if (m_Players.Find(uid, pd))
		{
			if (name != "")
				pd.Name = name;
			return pd;
		}
		pd = new EDZ_QPlayerData;
		string f = PlayerFile(uid);
		if (FileExist(f) && !EDZ_QJson<EDZ_QPlayerData>.LoadFile(f, pd))
		{
			// never overwrite a file that could not be read: keep a copy aside and start this session from a fresh record
			int stamp = EDZ_QUtil.NowSeconds();
			string bad = f + ".bad-" + stamp.ToString();
			CopyFile(f, bad);
			Print("[EDZ_Quests] PLAYER FILE ERROR: " + f + " could not be parsed, copy kept as " + bad + ", starting a fresh record");
			pd = new EDZ_QPlayerData;
		}
		pd.UID = uid;
		if (name != "")
			pd.Name = name;
		return pd;
	}

	void SavePlayer(EDZ_QPlayerData pd)
	{
		JsonFileLoader<EDZ_QPlayerData>.JsonSaveFile(PlayerFile(pd.UID), pd);
		int d = m_Dirty.Find(pd.UID);
		if (d >= 0)
			m_Dirty.Remove(d);
	}

	void MarkDirty(string uid)
	{
		if (m_Dirty.Find(uid) < 0)
			m_Dirty.Insert(uid);
	}

	void SaveAll(bool flushPlaytime)
	{
		foreach (string uid, EDZ_QPlayerData pd : m_Players)
		{
			if (flushPlaytime)
				FlushPlaytime(uid, pd);
			if (m_Dirty.Find(uid) >= 0 || flushPlaytime)
				SavePlayer(pd);
		}
		m_Dirty.Clear();
	}

	EDZ_QPlayerData GetData(PlayerBase player)
	{
		if (!player || !player.GetIdentity())
			return null;
		return LoadPlayer(player.GetIdentity().GetId(), player.GetIdentity().GetName());
	}

	PlayerBase FindOnline(string uid)
	{
		PlayerBase p;
		if (m_Online.Find(uid, p))
			return p;
		return null;
	}

	// admin convenience: uid, Steam64 or (part of) a name
	PlayerBase FindPlayerLoose(string key)
	{
		string lk = EDZ_QUtil.Lower(key);
		foreach (string uid, PlayerBase p : m_Online)
		{
			if (!p || !p.GetIdentity())
				continue;
			if (uid == key || p.GetIdentity().GetPlainId() == key)
				return p;
		}
		foreach (string uid2, PlayerBase p2 : m_Online)
		{
			if (p2 && p2.GetIdentity() && EDZ_QUtil.Lower(p2.GetIdentity().GetName()).Contains(lk))
				return p2;
		}
		return null;
	}

	// ---------------- eligibility ----------------

	int AvailableIn(EDZ_QPlayerData pd, EDZ_QQuestDef q)
	{
		EDZ_QCompleted c = pd.FindCompleted(q.ID);
		if (!c)
			return 0;
		if (q.MaxCompletions > 0 && c.Count >= q.MaxCompletions)
			return -1;
		if (q.Repeat == "always")
			return 0;
		if (q.Repeat == "daily")
		{
			int lastDay = c.LastAt / 86400;
			if (EDZ_QUtil.DayNumber() > lastDay)
				return 0;
			return (lastDay + 1) * 86400 - EDZ_QUtil.NowSeconds();
		}
		if (q.Repeat == "weekly")
		{
			int lastWeek = (c.LastAt / 86400 + 5) / 7;
			if (EDZ_QUtil.WeekNumber() > lastWeek)
				return 0;
			return ((lastWeek + 1) * 7 - 5) * 86400 - EDZ_QUtil.NowSeconds();
		}
		if (q.Repeat == "cooldown")
		{
			int left = c.LastAt + q.CooldownSeconds - EDZ_QUtil.NowSeconds();
			if (left <= 0)
				return 0;
			return left;
		}
		return -1;   // "none": once only
	}

	bool PrereqsMet(EDZ_QPlayerData pd, EDZ_QQuestDef q)
	{
		if (!LevelMet(pd, q))
			return false;
		if (!HardlineMet(pd, q))
			return false;
		foreach (string pre : q.Prerequisites)
		{
			if (!pd.HasCompleted(pre))
				return false;
		}
		foreach (string ach : q.RequiredAchievements)
		{
			if (!AchievementMet(pd, ach))
				return false;
		}
		return true;
	}

	bool CanTake(EDZ_QPlayerData pd, EDZ_QQuestDef q, out string reason)
	{
		if (pd.FindActive(q.ID))
		{
			reason = "Você já possui esta missão.";
			return false;
		}
		if (!LevelMet(pd, q))
		{
			reason = "Alcance " + LevelTitle(q.RequiredLevel) + " primeiro.";
			return false;
		}
		if (!HardlineMet(pd, q))
		{
			reason = "Você precisa de " + q.RequiredHardlineReputation.ToString() + " de reputação para isso. Você tem " + HardlineOf(pd).ToString() + ".";
			return false;
		}
		if (!PrereqsMet(pd, q))
		{
			reason = "Você ainda não está pronto para isso.";
			return false;
		}
		int wait = AvailableIn(pd, q);
		if (wait < 0)
		{
			reason = "Você já concluiu esta missão.";
			return false;
		}
		if (wait > 0)
		{
			reason = "Disponível novamente em " + EDZ_QUtil.Duration(wait) + ".";
			return false;
		}
		if (pd.Active.Count() >= m_Settings.MaxActiveQuests)
		{
			reason = "Seu diário está cheio (" + m_Settings.MaxActiveQuests.ToString() + " missões). Conclua ou abandone uma primeiro.";
			return false;
		}
		reason = "";
		return true;
	}

	string QuestState(EDZ_QPlayerData pd, EDZ_QQuestDef q)
	{
		EDZ_QActive act = pd.FindActive(q.ID);
		if (act)
		{
			if (AllDone(q, act))
				return EDZ_QConst.ST_COMPLETE;
			return EDZ_QConst.ST_ACTIVE;
		}
		if (!PrereqsMet(pd, q))
			return EDZ_QConst.ST_LOCKED;
		if (AvailableIn(pd, q) != 0)
			return EDZ_QConst.ST_DONE;
		return EDZ_QConst.ST_AVAILABLE;
	}

	// ---------------- accept / progress / complete ----------------

	// npc = the NPC talked to (null for auto-accept and admin gives)
	bool Accept(PlayerBase player, string questId, EDZ_QNPCDef npc, bool silent)
	{
		EDZ_QPlayerData pd = GetData(player);
		EDZ_QQuestDef q = FindQuest(questId);
		if (!pd || !q)
			return false;
		if (npc && q.GiverNPC != npc.ID)
		{
			SendMenu(player, npc, NPCName(q.GiverNPC) + " oferece essa missão, não eu.");
			return false;
		}
		string why;
		if (!CanTake(pd, q, why))
		{
			if (!silent)
				SendMenu(player, npc, why);
			return false;
		}
		EDZ_QActive act = new EDZ_QActive;
		act.QuestID = q.ID;
		act.AcceptedAt = EDZ_QUtil.NowSeconds();
		for (int i = 0; i < q.Objectives.Count(); i++)
		{
			EDZ_QObjectiveProgress pr = new EDZ_QObjectiveProgress;
			pr.Index = i;
			if (q.Objectives[i].Type == EDZ_QConst.OBJ_STAT)
				pr.Start = pd.GetStat(q.Objectives[i].Stat);
			act.Objectives.Insert(pr);
		}
		pd.Active.Insert(act);
		if (pd.Tracked == "")
			pd.Tracked = q.ID;
		MarkDirty(pd.UID);
		Notify(player, "Quest accepted", q.Name);
		foreach (EDZ_QItem si : q.StartItems)
			GiveItem(player, si);
		if (q.StartItems.Count() > 0)
			Notify(player, "Received", EDZ_QUtil.ItemSummary(q.StartItems));
		EnsureStashes(player, pd);
		EnsureSpawns(player, pd);
		RecountObjectSets();
		if (npc)
		{
			Voice(npc, q.AcceptSound);
			NpcEmote(npc, q.AcceptEmote, 0);
		}
		// objectives that can already be true: a talk objective at the giver, collect items already carried
		Reevaluate(player, pd, q, act);
		if (pd.FindActive(q.ID) == act && AllDone(q, act) && (q.AutoComplete || q.Objectives.Count() == 0))
			Complete(player, pd, q, act, npc);
		SavePlayer(pd);
		SendState(player);
		if (!silent)
			SendMenu(player, npc, q.AcceptText);
		return true;
	}

	bool AllDone(EDZ_QQuestDef q, EDZ_QActive act)
	{
		foreach (EDZ_QObjectiveProgress pr : act.Objectives)
		{
			if (!pr.Done)
				return false;
		}
		return true;
	}

	// which objectives currently count: the first unfinished one (sequential) or every unfinished one
	bool IsObjectiveActive(EDZ_QQuestDef q, EDZ_QActive act, int index)
	{
		if (index < 0 || index >= act.Objectives.Count())
			return false;
		if (act.Objectives[index].Done)
			return false;
		if (!q.Sequential)
			return true;
		for (int i = 0; i < index; i++)
		{
			if (!act.Objectives[i].Done)
				return false;
		}
		return true;
	}

	void Advance(PlayerBase player, EDZ_QPlayerData pd, EDZ_QQuestDef q, EDZ_QActive act, int index, int add)
	{
		EDZ_QObjectiveProgress pr = act.Objectives[index];
		EDZ_QObjectiveDef o = q.Objectives[index];
		pr.Count += add;
		if (pr.Count > o.Count)
			pr.Count = o.Count;
		MarkDirty(pd.UID);
		if (pr.Count >= o.Count)
		{
			pr.Done = true;
			Notify(player, q.Name, "Objetivo concluído: " + o.Text);
			if (AllDone(q, act))
			{
				if (q.AutoComplete || q.TurnIn() == "")
					Complete(player, pd, q, act, null);
				else
					Notify(player, q.Name, "Todos os objetivos concluídos. Retorne a " + NPCName(q.TurnIn()) + ".");
			}
		}
		else if (o.Type == EDZ_QConst.OBJ_KILL || o.Type == EDZ_QConst.OBJ_CRAFT || o.Type == EDZ_QConst.OBJ_ACTION)
		{
			Notify(player, q.Name, o.Text + "  " + pr.Count.ToString() + "/" + o.Count.ToString());
		}
		if (pd.FindActive(q.ID) == act)
		{
			EnsureStashes(player, pd);
			EnsureSpawns(player, pd);
			RecountObjectSets();
		}
		SendState(player);
	}

	// objectives whose truth can be checked at any time (collect, stat, travel-at-accept)
	void Reevaluate(PlayerBase player, EDZ_QPlayerData pd, EDZ_QQuestDef q, EDZ_QActive act)
	{
		for (int i = 0; i < q.Objectives.Count(); i++)
		{
			if (!IsObjectiveActive(q, act, i))
				continue;
			EDZ_QObjectiveDef o = q.Objectives[i];
			EDZ_QObjectiveProgress pr = act.Objectives[i];
			if (o.Type == EDZ_QConst.OBJ_COLLECT)
			{
				int have = CountItems(player, o.Classes);
				if (have >= o.Count)
				{
					pr.Count = o.Count;
					Advance(player, pd, q, act, i, 0);
					if (!q.Sequential)
						continue;
					return;
				}
				if (have != pr.Count)
				{
					pr.Count = have;
					MarkDirty(pd.UID);
				}
			}
			else if (o.Type == EDZ_QConst.OBJ_STAT)
			{
				int grown = pd.GetStat(o.Stat) - pr.Start;
				if (grown >= o.Count)
				{
					pr.Count = o.Count;
					Advance(player, pd, q, act, i, 0);
					if (!q.Sequential)
						continue;
					return;
				}
				if (grown != pr.Count)
				{
					pr.Count = grown;
					MarkDirty(pd.UID);
				}
			}
			else if (o.Type == EDZ_QConst.OBJ_TRAVEL)
			{
				if (vector.Distance(player.GetPosition(), o.Position) <= o.Radius)
				{
					Advance(player, pd, q, act, i, o.Count);
					if (!q.Sequential)
						continue;
					return;
				}
			}
		}
	}

	// "0,2" -> [0, 2]; anything that is not a plain number becomes -1 and fails the range check
	array<int> ParsePicks(string s)
	{
		array<int> picks = new array<int>;
		TStringArray parts = new TStringArray;
		s.Split(",", parts);
		foreach (string part : parts)
		{
			string digits = part.Trim();
			if (digits == "")
				continue;
			bool plain = true;
			for (int c = 0; c < digits.Length(); c++)
			{
				string ch = digits.Get(c);
				int code = ch.ToAscii();
				if (code < 48 || code > 57)
					plain = false;
			}
			if (plain && digits.Length() < 6)
				picks.Insert(digits.ToInt());
			else
				picks.Insert(-1);
		}
		return picks;
	}

	// exactly `need` picks, each a position in a list of `count`, none twice. The client only proposes; this decides.
	bool PicksOk(array<int> picks, int need, int count)
	{
		if (need < 1 || !picks || picks.Count() != need)
			return false;
		for (int i = 0; i < picks.Count(); i++)
		{
			if (picks[i] < 0 || picks[i] >= count)
				return false;
			for (int j = 0; j < i; j++)
			{
				if (picks[j] == picks[i])
					return false;
			}
		}
		return true;
	}

	// a choice nobody could be asked about (the quest completed by itself, an admin completed it): it waits with the
	// pending rewards and is picked at any quest NPC
	void ParkChoice(PlayerBase player, EDZ_QPlayerData pd, EDZ_QQuestDef q, int need)
	{
		EDZ_QPendingReward waiting = new EDZ_QPendingReward;
		waiting.Source = q.Name;
		waiting.Date = EDZ_QUtil.Today();
		waiting.Picks = need;
		foreach (EDZ_QItem option : q.RewardChoices)
			waiting.Choices.Insert(option);
		pd.Pending.Insert(waiting);
		Notify(player, "Reward to choose", q.Name + ": escolha " + need.ToString() + " de " + q.RewardChoices.Count().ToString() + " em qualquer NPC de missões (Diário, Coletar recompensas).");
	}

	// picks = the RewardChoices positions the player chose at the turn-in; null when nobody was asked
	void Complete(PlayerBase player, EDZ_QPlayerData pd, EDZ_QQuestDef q, EDZ_QActive act, EDZ_QNPCDef npc, array<int> picks = null)
	{
		int idx = pd.Active.Find(act);
		if (idx < 0)
			return;   // already completed (e.g. a second objective finished in the same event)
		pd.Active.Remove(idx);
		EDZ_QCompleted c = pd.FindCompleted(q.ID);
		if (!c)
		{
			c = new EDZ_QCompleted;
			c.QuestID = q.ID;
			pd.Completed.Insert(c);
		}
		c.Count++;
		c.LastAt = EDZ_QUtil.NowSeconds();
		pd.AddStat(EDZ_QConst.STAT_QUESTS, 1);
		if (pd.Tracked == q.ID)
			pd.Tracked = "";
		RemoveStashes(pd.UID, q.ID, false);
		RemoveSpawns(pd.UID, q.ID);
		RecountObjectSets();
		// Rewards are always paid; of RewardChoices the player keeps the picks
		array<ref EDZ_QItem> pay = new array<ref EDZ_QItem>;
		foreach (EDZ_QItem always : q.Rewards)
			pay.Insert(always);
		int need = q.ChoicePicks();
		if (need > 0 && PicksOk(picks, need, q.RewardChoices.Count()))
		{
			foreach (int pick : picks)
				pay.Insert(q.RewardChoices[pick]);
		}
		else if (need > 0)
			ParkChoice(player, pd, q, need);
		else if (q.RewardChoices)
		{
			foreach (EDZ_QItem whole : q.RewardChoices)
				pay.Insert(whole);
		}
		GiveRewards(player, pd, pay, q.Name, npc);
		Notify(player, "Quest complete", q.Name);
		int xp = q.Experience;
		if (xp <= 0)
			xp = m_Settings.DefaultExperience;
		if (c.Count > 1 && !m_Settings.ExperienceOnRepeat)
			xp = 0;
		AddExperience(player, pd, xp, q.Name);
		AddHardlineReputation(player, q.HardlineReputation, q.Name);
		if (npc)
		{
			Voice(npc, q.CompleteSound);
			NpcEmote(npc, q.CompleteEmote, 0);
		}
		if (m_Settings.AnnounceQuestsToAll)
			NotifyAll("Quest complete", pd.Name + " concluiu " + q.Name);
		if (m_Settings.WebhookOnQuestComplete)
			Webhook(":scroll: **" + pd.Name + "** completed **" + q.Name + "** on " + m_Settings.WebhookServerName);
		Print("[EDZ_Quests] " + pd.Name + " completed " + q.ID);
		MarkDirty(pd.UID);
		CheckAchievements(player, pd);
		if (q.FollowUp != "" && q.FollowUp != q.ID)
			GetGame().GetCallQueue(CALL_CATEGORY_SYSTEM).CallLater(this.AcceptFollowUp, 250, false, player, q.FollowUp);   // deferred: Complete -> Accept -> Complete must never recurse
		SavePlayer(pd);
		SendState(player);
	}

	void AcceptFollowUp(PlayerBase player, string questId)
	{
		if (!player || !player.GetIdentity())
			return;
		EDZ_QPlayerData pd = GetData(player);
		EDZ_QQuestDef next = FindQuest(questId);
		string why;
		if (pd && next && CanTake(pd, next, why))
			Accept(player, questId, null, true);
	}

	void GiveRewards(PlayerBase player, EDZ_QPlayerData pd, array<ref EDZ_QItem> allItems, string source, EDZ_QNPCDef npc)
	{
		if (allItems.Count() == 0)
			return;
		// vehicles are parked at the NPC; without a spot (or when it is taken) they wait as a pending reward
		array<ref EDZ_QItem> items = new array<ref EDZ_QItem>;
		array<ref EDZ_QItem> parked = new array<ref EDZ_QItem>;
		foreach (EDZ_QItem vi : allItems)
		{
			if (!IsVehicleClass(vi.ClassName))
				items.Insert(vi);
			else if (!SpawnVehicleReward(player, npc, vi))
				parked.Insert(vi);
		}
		if (parked.Count() > 0)
		{
			EDZ_QPendingReward vp = new EDZ_QPendingReward;
			vp.Source = source;
			vp.Date = EDZ_QUtil.Today();
			foreach (EDZ_QItem pv : parked)
				vp.Items.Insert(pv);
			pd.Pending.Insert(vp);
			Notify(player, "Vehicle waiting", EDZ_QUtil.ItemSummary(parked) + " - retire em um NPC de missões com vaga livre para veículos.");
		}
		if (items.Count() == 0)
			return;
		if (m_Settings.RewardsToInventory && player.IsAlive() && !InVehicle(player))
		{
			foreach (EDZ_QItem it : items)
				GiveItem(player, it);
			Notify(player, "Reward", EDZ_QUtil.ItemSummary(items) + " (verifique seu inventário e o chão)");
			return;
		}
		EDZ_QPendingReward pr = new EDZ_QPendingReward;
		pr.Source = source;
		pr.Date = EDZ_QUtil.Today();
		foreach (EDZ_QItem it2 : items)
			pr.Items.Insert(it2);
		pd.Pending.Insert(pr);
		Notify(player, "Reward waiting", EDZ_QUtil.ItemSummary(items) + " - retire em qualquer NPC de missões.");
	}

	bool InVehicle(PlayerBase p)
	{
		if (!p)
			return false;
		if (p.GetCommand_Vehicle())
			return true;
		return Transport.Cast(p.GetParent()) != null;
	}

	void Fail(PlayerBase player, EDZ_QPlayerData pd, EDZ_QQuestDef q, EDZ_QActive act, string why)
	{
		int idx = pd.Active.Find(act);
		if (idx >= 0)
			pd.Active.Remove(idx);
		if (pd.Tracked == q.ID)
			pd.Tracked = "";
		TakeStartItems(player, q);
		RemoveStashes(pd.UID, q.ID, true);
		RemoveSpawns(pd.UID, q.ID);
		RecountObjectSets();
		MarkDirty(pd.UID);
		Notify(player, "Quest failed", q.Name + ": " + why);
		SendState(player);
	}

	// picks = the reward options chosen in the menu (quests with RewardChoices), null from a client that sent none
	void TurnIn(PlayerBase player, string questId, EDZ_QNPCDef npc, array<int> picks = null)
	{
		EDZ_QPlayerData pd = GetData(player);
		EDZ_QQuestDef q = FindQuest(questId);
		if (!pd || !q)
			return;
		EDZ_QActive act = pd.FindActive(questId);
		if (!act)
		{
			SendMenu(player, npc, "Você não possui essa missão.");
			return;
		}
		string turnIn = q.TurnIn();
		if (!npc || (turnIn != "any" && turnIn != npc.ID))
		{
			SendMenu(player, npc, "Entregue esta missão a " + NPCName(turnIn) + ".");
			return;
		}
		Reevaluate(player, pd, q, act);
		if (!AllDone(q, act))
		{
			Voice(npc, q.ProgressSound);
			NpcEmote(npc, q.ProgressEmote, 0);
			SendMenu(player, npc, q.ProgressText);
			return;
		}
		// deliveries: the items must still be there and are taken now
		for (int i = 0; i < q.Objectives.Count(); i++)
		{
			EDZ_QObjectiveDef o = q.Objectives[i];
			if (o.Type == EDZ_QConst.OBJ_COLLECT && o.Consume)
			{
				if (CountItems(player, o.Classes) < o.Count)
				{
					act.Objectives[i].Done = false;
					act.Objectives[i].Count = CountItems(player, o.Classes);
					MarkDirty(pd.UID);
					SendState(player);
					SendMenu(player, npc, "Você não possui mais todos os itens para: " + o.Text);
					return;
				}
			}
		}
		// a quest with a reward choice is only handed in together with a valid pick; nothing is taken before that
		int need = q.ChoicePicks();
		if (need > 0 && !PicksOk(picks, need, q.RewardChoices.Count()))
		{
			if (!picks)
				SendMenu(player, npc, "Esta missão permite escolher a recompensa. Atualize o mod EDZ Quests para entregá-la.");
			else
				SendMenu(player, npc, "Escolha " + need.ToString() + " de " + q.RewardChoices.Count().ToString() + " recompensas e entregue a missão.");
			return;
		}
		for (int j = 0; j < q.Objectives.Count(); j++)
		{
			EDZ_QObjectiveDef o2 = q.Objectives[j];
			if (o2.Type == EDZ_QConst.OBJ_COLLECT && o2.Consume)
				TakeItems(player, o2.Classes, o2.Count);
		}
		Complete(player, pd, q, act, npc, picks);
		SendMenu(player, npc, q.CompleteText);
	}

	// start items go back when the quest ends without a turn-in (best effort: whatever is still carried)
	void TakeStartItems(PlayerBase player, EDZ_QQuestDef q)
	{
		if (!player || !q)
			return;
		foreach (EDZ_QItem si : q.StartItems)
		{
			TStringArray one = new TStringArray;
			one.Insert(si.ClassName);
			TakeItems(player, one, si.Quantity);
		}
	}

	// %1 = the player's name, %NPC% = the NPC's name
	string Fill(string s, string playerName, string npcName)
	{
		if (s == "")
			return s;
		string r = s;
		r.Replace("%1", playerName);
		r.Replace("%NPC%", npcName);
		return r;
	}

	// the victim is one of the listed kinds (infected / animal / player / ai) or classes (or a child of one)
	bool VictimMatches(Object victim, string kind, TStringArray list)
	{
		foreach (string vc : list)
		{
			if (EDZ_QUtil.Lower(vc) == kind || victim.IsKindOf(vc))
				return true;
		}
		return false;
	}

	// kill medals with a Classes or Weapons list ("ten bears", "five infected with a bolt-action") count on ach_<ID>;
	// their Stat says which kind of kill they are about (kills_total = any), the lists narrow it down
	void CountFilteredKill(EDZ_QPlayerData pd, Object victim, string kind, string weapon)
	{
		foreach (EDZ_QAchievementDef ka : m_Achievements.Entries)
		{
			if (!ka.Filtered() || MedalComplete(pd, ka))
				continue;
			if (ka.Stat != EDZ_QConst.STAT_KILLS_TOTAL && ka.Stat != "kills_" + kind)
				continue;
			if (ka.Classes.Count() > 0 && !VictimMatches(victim, kind, ka.Classes))
				continue;
			if (ka.Weapons.Count() > 0 && !WeaponMatches(weapon, ka.Weapons))
				continue;
			pd.AddStat(ka.CountKey(), 1);
		}
	}

	// a kill objective counts this kill: the victim is one of its Classes (or it lists none), inside its area when it
	// has one, and made with one of its Weapons when it lists any. `weapon` is the class of what did the killing (the
	// firearm or the thing in the hands), empty for bare hands.
	bool KillCounts(EDZ_QObjectiveDef o, Object victim, string kind, string weapon, vector where)
	{
		bool match = o.Classes.Count() == 0;
		if (!match)
		{
			foreach (string c : o.Classes)
			{
				string lc = EDZ_QUtil.Lower(c);
				if (lc == kind || victim.IsKindOf(c))
				{
					match = true;
					break;
				}
			}
		}
		if (!match)
			return false;
		if (o.HasPosition() && o.Radius > 0 && vector.Distance(where, o.Position) > o.Radius)
			return false;
		if (o.Weapons.Count() > 0 && !WeaponMatches(weapon, o.Weapons))
			return false;
		return true;
	}

	bool WeaponMatches(string weapon, TStringArray list)
	{
		if (weapon == "")
			return false;
		foreach (string w : list)
		{
			if (EDZ_QUtil.Lower(w) == EDZ_QUtil.Lower(weapon) || GetGame().IsKindOf(weapon, w))
				return true;
		}
		return false;
	}

	bool ResultMatches(TStringArray results, string cls)
	{
		if (!results)
			return false;
		foreach (string r : results)
		{
			if (r == "")
				continue;
			if (EDZ_QUtil.Lower(r) == EDZ_QUtil.Lower(cls) || GetGame().IsKindOf(r, cls))
				return true;
		}
		return false;
	}

	void Abandon(PlayerBase player, string questId)
	{
		EDZ_QPlayerData pd = GetData(player);
		EDZ_QQuestDef q = FindQuest(questId);
		if (!pd || !q)
			return;
		EDZ_QActive act = pd.FindActive(questId);
		if (!act)
			return;
		if (!q.AbandonAllowed)
		{
			SendMessage(player, "Esta missão não pode ser abandonada.");
			return;
		}
		int idx = pd.Active.Find(act);
		if (idx >= 0)
			pd.Active.Remove(idx);
		if (pd.Tracked == q.ID)
			pd.Tracked = "";
		TakeStartItems(player, q);
		RemoveStashes(pd.UID, q.ID, true);
		RemoveSpawns(pd.UID, q.ID);
		RecountObjectSets();
		SavePlayer(pd);
		Notify(player, "Quest abandoned", q.Name);
		SendState(player);
		SendMenu(player, NearestNPC(player.GetPosition()), "Missão abandonada: " + q.Name + ".");
	}

	void Track(PlayerBase player, string questId)
	{
		EDZ_QPlayerData pd = GetData(player);
		if (!pd)
			return;
		if (questId != "" && !pd.FindActive(questId))
			return;
		pd.Tracked = questId;
		MarkDirty(pd.UID);
		SendState(player);
		SendMenu(player, NearestNPC(player.GetPosition()), "");
	}

	// the player picked from a pending choice ("<n>|<i>,<j>"): hand the picks over and drop the entry
	bool ClaimChoice(PlayerBase player, EDZ_QPlayerData pd, string arg, EDZ_QNPCDef here)
	{
		int bar = arg.IndexOf("|");
		int entry = -1;
		array<int> picks;
		if (bar > 0)
		{
			array<int> head = ParsePicks(arg.Substring(0, bar));
			if (head.Count() == 1)
				entry = head[0];
			picks = ParsePicks(arg.Substring(bar + 1, arg.Length() - bar - 1));
		}
		if (entry < 0 || entry >= pd.Pending.Count() || !pd.Pending[entry].IsChoice())
		{
			SendMenu(player, here, "Essa escolha não está mais pendente. Abra Coletar recompensas novamente.");
			return false;
		}
		EDZ_QPendingReward waiting = pd.Pending[entry];
		int need = waiting.ChoicePicks();
		if (!PicksOk(picks, need, waiting.Choices.Count()))
		{
			SendMenu(player, here, "Escolha " + need.ToString() + " de " + waiting.Choices.Count().ToString() + " recompensas.");
			return false;
		}
		array<ref EDZ_QItem> chosen = new array<ref EDZ_QItem>;
		foreach (int pick : picks)
			chosen.Insert(waiting.Choices[pick]);
		string source = waiting.Source;
		pd.Pending.RemoveOrdered(entry);
		GiveRewards(player, pd, chosen, source, here);
		MarkDirty(pd.UID);
		return true;
	}

	// arg "" = collect what waits; "<n>|<i>,<j>" = first take the picks for the pending choice n (0.9.0)
	void Claim(PlayerBase player, string arg = "")
	{
		EDZ_QPlayerData pd = GetData(player);
		if (!pd)
			return;
		if (pd.Pending.Count() == 0)
		{
			SendMenu(player, NearestNPC(player.GetPosition()), "Nenhuma recompensa disponível para coletar.");
			return;
		}
		if (InVehicle(player))
		{
			SendMenu(player, NearestNPC(player.GetPosition()), "Saia do veículo primeiro.");
			return;
		}
		// MD-05: pending rewards are handed over by a mission NPC, never in the middle of the map (the journal keeps
		// tracking and abandoning remote, but paying needs the same NPC that pays the quests)
		EDZ_QNPCDef here = NearestNPC(player.GetPosition());
		if (!here)
		{
			SendMenu(player, null, "Retire suas recompensas falando com um NPC de missões.");
			return;
		}
		int n = 0;
		int choicesLeft = 0;
		if (arg != "")
		{
			if (!ClaimChoice(player, pd, arg, here))
				return;
			n++;
		}
		array<ref EDZ_QPendingReward> keep = new array<ref EDZ_QPendingReward>;
		foreach (EDZ_QPendingReward pr : pd.Pending)
		{
			// a choice is never handed out unasked: it stays until the player picks
			if (pr.IsChoice())
			{
				keep.Insert(pr);
				choicesLeft++;
				continue;
			}
			EDZ_QPendingReward still;
			foreach (EDZ_QItem it : pr.Items)
			{
				if (IsVehicleClass(it.ClassName) && !SpawnVehicleReward(player, here, it))
				{
					if (!still)
					{
						still = new EDZ_QPendingReward;
						still.Source = pr.Source;
						still.Date = pr.Date;
					}
					still.Items.Insert(it);
					continue;
				}
				if (!IsVehicleClass(it.ClassName))
					GiveItem(player, it);
				n++;
			}
			if (still)
				keep.Insert(still);
		}
		pd.Pending.Clear();
		foreach (EDZ_QPendingReward k : keep)
			pd.Pending.Insert(k);
		if (keep.Count() > choicesLeft)
			Notify(player, "Vehicle still waiting", "Este NPC não tem vaga livre para veículos; procure outro NPC de missões.");
		SavePlayer(pd);
		if (n == 0 && choicesLeft > 0)
		{
			// only a client without the picker sends a plain collect while a choice waits
			SendMenu(player, here, "Existe uma recompensa pendente de escolha. Atualize o mod EDZ Quests para selecioná-la.");
			return;
		}
		Notify(player, "Rewards collected", "Verifique seu inventário e o chão ao seu redor.");
		string collected = "Recompensas coletadas (" + n.ToString() + " tipos de itens).";
		if (choicesLeft > 0)
			collected += " Another choice is waiting: press Collect rewards again.";
		SendMenu(player, here, collected);
	}

	// ---------------- inventory helpers ----------------

	bool MatchesAny(Object obj, TStringArray classes)
	{
		if (!obj)
			return false;
		foreach (string c : classes)
		{
			if (obj.IsKindOf(c))
				return true;
		}
		return false;
	}

	int CountItems(PlayerBase p, TStringArray classes)
	{
		if (!p || classes.Count() == 0)
			return 0;
		array<EntityAI> items = new array<EntityAI>;
		p.GetInventory().EnumerateInventory(InventoryTraversalType.PREORDER, items);
		int n = 0;
		foreach (EntityAI e : items)
		{
			if (!MatchesAny(e, classes))
				continue;
			ItemBase ib = ItemBase.Cast(e);
			if (ib && ib.HasQuantity() && ib.ConfigGetBool("canBeSplit"))
				n += ib.GetQuantity();
			else
				n += 1;
		}
		return n;
	}

	void TakeItems(PlayerBase p, TStringArray classes, int count)
	{
		array<EntityAI> items = new array<EntityAI>;
		p.GetInventory().EnumerateInventory(InventoryTraversalType.PREORDER, items);
		int left = count;
		foreach (EntityAI e : items)
		{
			if (left <= 0)
				break;
			if (!MatchesAny(e, classes))
				continue;
			ItemBase ib = ItemBase.Cast(e);
			if (ib && ib.HasQuantity() && ib.ConfigGetBool("canBeSplit"))
			{
				int q = ib.GetQuantity();
				if (q > left)
				{
					ib.SetQuantity(q - left);
					left = 0;
				}
				else
				{
					left -= q;
					GetGame().ObjectDelete(e);
				}
			}
			else
			{
				left -= 1;
				GetGame().ObjectDelete(e);
			}
		}
	}

	void GiveItem(PlayerBase p, EDZ_QItem item)
	{
		PlaceItem(p, item, p, 0);
	}

	// one list entry placed on or in 'parent' (the player at the top level): Quantity = stack for stackables, copies
	// otherwise; then Fill, then its own Attachments and Items, recursively. What does not fit in a container goes to
	// the owner, then the ground at their feet, and the log says so; nothing is dropped silently.
	void PlaceItem(EntityAI parent, EDZ_QItem item, PlayerBase owner, int depth)
	{
		if (!parent || !item || item.ClassName == "" || depth > 6)
			return;
		int remaining = item.Quantity;
		if (remaining < 1)
			remaining = 1;
		int guard = 0;
		while (remaining > 0 && guard < 50)
		{
			guard++;
			EntityAI e = CreateOn(parent, item.ClassName, owner, depth);
			if (!e)
				return;
			if (depth == 0 && owner && item.Items.Count() > 0)
			{
				e = PackablePlace(e, item.ClassName, owner);
				if (!e)
					return;
			}
			ItemBase ib = ItemBase.Cast(e);
			if (ib && ib.HasQuantity() && ib.ConfigGetBool("canBeSplit"))
			{
				int give = remaining;
				int maxq = ib.GetQuantityMax();
				if (maxq > 0 && give > maxq)
					give = maxq;
				ib.SetQuantity(give);
				remaining -= give;
			}
			else
			{
				remaining -= 1;
			}
			DressItem(e, item, owner, depth + 1);
		}
	}

	// Fill, Attachments and Items of an entity that already exists
	void DressItem(EntityAI e, EDZ_QItem item, PlayerBase owner, int depth)
	{
		if (item.Fill > 0)
			SetFill(e, item.Fill);
		else if (item.Fill < 0)
			SetFill(e, 0);
		foreach (string att : item.Attachments)
			PlaceItem(e, EDZ_QItem.Make(att, 1), owner, depth);
		foreach (EDZ_QItem sub : item.Items)
			PlaceItem(e, sub, owner, depth);
		// a firearm keeps its own record of what is on it. The parts above were fitted behind its back, and it still
		// said "no magazine" with one attached: have the game check the weapon against what it really carries
		Weapon_Base wpn = Weapon_Base.Cast(e);
		if (wpn && (item.Attachments.Count() > 0 || item.Items.Count() > 0))
		{
			wpn.ValidateAndRepair();
			wpn.Synchronize();
		}
	}

	// Clothing with room inside (a backpack, a vest) takes items only while it is worn, held or on the ground. When the
	// player already wears a bag, a rewarded bag lands inside that one, could not be filled there, and its contents
	// were handed over loose. A bag that is to arrive packed therefore goes into the hands when they are free, else to
	// the ground at the feet (the reward notice says to check the ground).
	EntityAI PackablePlace(EntityAI e, string cls, PlayerBase owner)
	{
		if (!e.IsClothing() || !e.GetInventory().GetCargo())
			return e;
		InventoryLocation il = new InventoryLocation;
		e.GetInventory().GetCurrentInventoryLocation(il);
		if (il.GetType() != InventoryLocationType.CARGO)
			return e;
		GetGame().ObjectDelete(e);
		EntityAI held;
		if (!owner.GetHumanInventory().GetEntityInHands())
			held = owner.GetHumanInventory().CreateInHands(cls);
		if (held)
			return held;
		EntityAI atFeet = EntityAI.Cast(GetGame().CreateObjectEx(cls, owner.GetPosition(), ECE_PLACE_ON_SURFACE));
		if (atFeet)
			Print("[EDZ_Quests] " + cls + " arrives packed, so it was put at the player's feet (a packed bag does not go inside another bag)");
		return atFeet;
	}

	// the entity itself: a slot on the parent first (not for the player: a jacket reward goes to the inventory as
	// before, not onto the body), then the parent's cargo, then the owner's inventory, then the ground
	EntityAI CreateOn(EntityAI parent, string cls, PlayerBase owner, int depth)
	{
		EntityAI e;
		if (depth > 0)
			e = parent.GetInventory().CreateAttachment(cls);
		if (!e)
			e = parent.GetInventory().CreateInInventory(cls);
		if (!e && depth > 0)
			e = parent.GetInventory().CreateEntityInCargo(cls);   // a container that itself sits in cargo takes items this way only
		if (e)
			return e;
		if (owner && parent != owner)
		{
			e = owner.GetInventory().CreateInInventory(cls);
			if (!e)
				e = CreateInWornCargo(owner, cls);
			if (e)
			{
				Print("[EDZ_Quests] " + cls + " did not fit in " + parent.GetType() + ", put in the player's inventory instead");
				return e;
			}
		}
		if (owner)
		{
			e = EntityAI.Cast(GetGame().CreateObjectEx(cls, owner.GetPosition(), ECE_PLACE_ON_SURFACE));
			if (e)
			{
				if (parent != owner)
					Print("[EDZ_Quests] " + cls + " did not fit in " + parent.GetType() + " or the inventory, dropped at the player's feet");
				return e;
			}
		}
		Print("[EDZ_Quests] could not spawn " + cls + " for " + parent.GetType() + " (unknown class, or no room)");
		return null;
	}

	// the cargo of whatever the player wears or carries (jacket, trousers, vest, backpack): CreateInInventory on the
	// player does not always look there for an item that is already two containers deep
	EntityAI CreateInWornCargo(PlayerBase owner, string cls)
	{
		int n = owner.GetInventory().AttachmentCount();
		for (int i = 0; i < n; i++)
		{
			EntityAI worn = owner.GetInventory().GetAttachmentFromIndex(i);
			if (!worn || !worn.GetInventory() || !worn.GetInventory().GetCargo())
				continue;
			EntityAI e = worn.GetInventory().CreateEntityInCargo(cls);
			if (e)
				return e;
		}
		return null;
	}

	// how full one entity is, in its own units: rounds for a magazine or ammo pile, else the quantity (pills, ml, charge)
	void SetFill(EntityAI e, int fill)
	{
		Magazine mag = Magazine.Cast(e);
		if (mag)
		{
			int rounds = fill;
			if (rounds > mag.GetAmmoMax())
				rounds = mag.GetAmmoMax();
			mag.ServerSetAmmoCount(rounds);
			return;
		}
		ItemBase ib = ItemBase.Cast(e);
		if (ib && ib.HasQuantity())
		{
			float q = fill;
			if (q > ib.GetQuantityMax())
				q = ib.GetQuantityMax();
			ib.SetQuantity(q);
		}
	}

	// ---------------- events from the hooks ----------------

	PlayerBase KillerPlayer(Object killer)
	{
		PlayerBase p = PlayerBase.Cast(killer);
		if (p)
			return p;
		EntityAI e = EntityAI.Cast(killer);
		if (e)
			return PlayerBase.Cast(e.GetHierarchyRootPlayer());
		return null;
	}

	string VictimKind(Object victim)
	{
		if (victim.IsInherited(ZombieBase))
			return "infected";
		if (victim.IsInherited(AnimalBase))
			return "animal";
		PlayerBase vp = PlayerBase.Cast(victim);
		if (vp)
		{
			if (vp.GetIdentity())
				return "player";
			return "ai";
		}
		return "";
	}

	override void OnKill(Object killer, Object victim)
	{
		if (!victim)
			return;
		string kind = VictimKind(victim);
		if (kind == "")
			return;
		OnSpawnedKilled(victim, killer);
		PlayerBase vp = PlayerBase.Cast(victim);
		if (vp && vp.GetIdentity())
		{
			EDZ_QPlayerData vd = GetData(vp);
			if (vd)
			{
				vd.AddStat(EDZ_QConst.STAT_DEATHS, 1);
				MarkDirty(vd.UID);
				CheckAchievements(vp, vd);
				// quests flagged CancelOnDeath end here (reverse walk: Fail removes from the list)
				for (int da = vd.Active.Count() - 1; da >= 0; da--)
				{
					EDZ_QActive dact = vd.Active[da];
					EDZ_QQuestDef dq = FindQuest(dact.QuestID);
					if (dq && dq.CancelOnDeath)
						Fail(vp, vd, dq, dact, "você morreu");
				}
			}
		}
		PlayerBase k = KillerPlayer(killer);
		if (!k || !k.GetIdentity() || k == victim)
			return;
		string weapon = "";
		if (killer && killer != k)
			weapon = killer.GetType();
		EDZ_QPlayerData pd = GetData(k);
		if (!pd)
			return;
		pd.AddStat("kills_" + kind, 1);
		pd.AddStat(EDZ_QConst.STAT_KILLS_TOTAL, 1);
		CountFilteredKill(pd, victim, kind, weapon);
		MarkDirty(pd.UID);
		vector where = victim.GetPosition();
		for (int a = pd.Active.Count() - 1; a >= 0; a--)
		{
			EDZ_QActive act = pd.Active[a];
			EDZ_QQuestDef q = FindQuest(act.QuestID);
			if (!q)
				continue;
			for (int i = 0; i < q.Objectives.Count(); i++)
			{
				EDZ_QObjectiveDef o = q.Objectives[i];
				if (o.Type != EDZ_QConst.OBJ_KILL || !IsObjectiveActive(q, act, i))
					continue;
				if (!KillCounts(o, victim, kind, weapon, where))
					continue;
				Advance(k, pd, q, act, i, 1);
				if (q.Sequential)
					break;
			}
		}
		CreditSharedKills(k, victim, kind, weapon, where);
		CheckAchievements(k, pd);
	}

	override void OnAction(ActionData ad)
	{
		if (!GetGame().IsServer() || !GetGame().IsMultiplayer())
			return;
		if (!ad || !ad.m_Player || !ad.m_Action || !ad.m_Player.GetIdentity())
			return;
		PlayerBase player = ad.m_Player;
		string actionName = ad.m_Action.ClassName();
		if (actionName == "EDZ_ActionTalkQuestNPC" || actionName == "EDZ_ActionReadQuestBoard")
			return;
		Object target;
		if (ad.m_Target)
		{
			target = ad.m_Target.GetObject();
			if (!target)
				target = ad.m_Target.GetParent();
		}
		EDZ_QPlayerData pd = GetData(player);
		if (!pd)
			return;
		if (m_ActionLog.Find(pd.UID) >= 0)
		{
			string tgt = "";
			if (target)
				tgt = " on " + target.GetType();
			SendMessage(player, "action " + actionName + tgt);
		}
		pd.AddStat(EDZ_QConst.STAT_ACTIONS, 1);
		if (actionName.Contains("Fishing"))
			pd.AddStat(EDZ_QConst.STAT_FISH, 1);
		MarkDirty(pd.UID);
		if (OnStashAction(player, actionName, target))
			return;
		string la = EDZ_QUtil.Lower(actionName);
		for (int a = pd.Active.Count() - 1; a >= 0; a--)
		{
			EDZ_QActive act = pd.Active[a];
			EDZ_QQuestDef q = FindQuest(act.QuestID);
			if (!q)
				continue;
			for (int i = 0; i < q.Objectives.Count(); i++)
			{
				EDZ_QObjectiveDef o = q.Objectives[i];
				if (o.Type != EDZ_QConst.OBJ_ACTION || !IsObjectiveActive(q, act, i))
					continue;
				bool match = false;
				foreach (string c : o.Classes)
				{
					string lc = EDZ_QUtil.Lower(c);
					if (la == lc || la.IndexOf(lc) == 0)
					{
						match = true;
						break;
					}
				}
				if (!match)
					continue;
				if (o.Targets.Count() > 0 && !MatchesAny(target, o.Targets))
					continue;
				Advance(player, pd, q, act, i, 1);
				if (q.Sequential)
					break;
			}
		}
		CheckAchievements(player, pd);
	}

	override void OnCraft(PlayerBase player, string recipeName, TStringArray results)
	{
		if (!player || !player.GetIdentity())
			return;
		EDZ_QPlayerData pd = GetData(player);
		if (!pd)
			return;
		pd.AddStat(EDZ_QConst.STAT_CRAFTS, 1);
		MarkDirty(pd.UID);
		string lr = EDZ_QUtil.Lower(recipeName);
		for (int a = pd.Active.Count() - 1; a >= 0; a--)
		{
			EDZ_QActive act = pd.Active[a];
			EDZ_QQuestDef q = FindQuest(act.QuestID);
			if (!q)
				continue;
			for (int i = 0; i < q.Objectives.Count(); i++)
			{
				EDZ_QObjectiveDef o = q.Objectives[i];
				if (o.Type != EDZ_QConst.OBJ_CRAFT || !IsObjectiveActive(q, act, i))
					continue;
				bool match = o.Classes.Count() == 0;
				foreach (string c : o.Classes)
				{
					if (lr.Contains(EDZ_QUtil.Lower(c)) || ResultMatches(results, c))
					{
						match = true;
						break;
					}
				}
				if (!match)
					continue;
				Advance(player, pd, q, act, i, 1);
				if (q.Sequential)
					break;
			}
		}
		CheckAchievements(player, pd);
	}

	override void OnDrive(PlayerBase player)
	{
		if (!player || !player.GetIdentity())
			return;
		Transport t;
		HumanCommandVehicle hcv = player.GetCommand_Vehicle();
		if (hcv)
			t = hcv.GetTransport();
		if (!t)
			t = Transport.Cast(player.GetParent());
		if (!t)
			return;
		EDZ_QPlayerData pd = GetData(player);
		if (!pd)
			return;
		string key = "drove_" + t.GetType();
		if (pd.GetStat(key) == 0)
		{
			pd.AddStat(key, 1);
			pd.AddStat(EDZ_QConst.STAT_VEHICLES, 1);
		}
		MarkDirty(pd.UID);
		for (int a = pd.Active.Count() - 1; a >= 0; a--)
		{
			EDZ_QActive act = pd.Active[a];
			EDZ_QQuestDef q = FindQuest(act.QuestID);
			if (!q)
				continue;
			for (int i = 0; i < q.Objectives.Count(); i++)
			{
				EDZ_QObjectiveDef o = q.Objectives[i];
				if (o.Type != EDZ_QConst.OBJ_DRIVE || !IsObjectiveActive(q, act, i))
					continue;
				if (o.Classes.Count() > 0 && !MatchesAny(t, o.Classes))
					continue;
				Advance(player, pd, q, act, i, 1);
				if (q.Sequential)
					break;
			}
		}
		CheckAchievements(player, pd);
	}

	// talking to an NPC completes "talk" objectives for that NPC
	// Shared kill objectives: the kill counts for every other player near it who has the objective active
	void CreditSharedKills(PlayerBase killer, Object victim, string kind, string weapon, vector where)
	{
		if (!m_AnySharedKill)
			return;
		foreach (string uid, PlayerBase p : m_Online)
		{
			if (!p || p == killer || !p.GetIdentity() || !p.IsAlive())
				continue;
			EDZ_QPlayerData pd;
			if (!m_Players.Find(uid, pd))
				continue;
			for (int a = pd.Active.Count() - 1; a >= 0; a--)
			{
				EDZ_QActive act = pd.Active[a];
				EDZ_QQuestDef q = FindQuest(act.QuestID);
				if (!q)
					continue;
				for (int i = 0; i < q.Objectives.Count(); i++)
				{
					EDZ_QObjectiveDef o = q.Objectives[i];
					if (o.Type != EDZ_QConst.OBJ_KILL || !o.Shared || !IsObjectiveActive(q, act, i))
						continue;
					if (!KillCounts(o, victim, kind, weapon, where))
						continue;
					float reach = 100;
					if (o.HasPosition() && o.Radius > 0)
						reach = o.Radius + 30;
					if (vector.Distance(p.GetPosition(), where) > reach)
						continue;
					Advance(p, pd, q, act, i, 1);
					if (q.Sequential)
						break;
				}
			}
			CheckAchievements(p, pd);
		}
	}

	void OnTalk(PlayerBase player, EDZ_QPlayerData pd, EDZ_QNPCDef npc)
	{
		for (int a = pd.Active.Count() - 1; a >= 0; a--)
		{
			EDZ_QActive act = pd.Active[a];
			EDZ_QQuestDef q = FindQuest(act.QuestID);
			if (!q)
				continue;
			for (int i = 0; i < q.Objectives.Count(); i++)
			{
				EDZ_QObjectiveDef o = q.Objectives[i];
				if (o.Type != EDZ_QConst.OBJ_TALK || !IsObjectiveActive(q, act, i))
					continue;
				if (o.NPC != npc.ID && o.NPC != "any")
					continue;
				Advance(player, pd, q, act, i, 1);
				if (q.Sequential)
					break;
			}
		}
	}

	// ---------------- tick ----------------

	void Tick()
	{
		m_TickCount++;
		float now = GetGame().GetTickTime();
		bool invCheck = (now - m_LastInvCheck) >= m_Settings.InventoryCheckSeconds;
		if (invCheck)
			m_LastInvCheck = now;
		bool distCheck = (now - m_LastDistance) >= m_Settings.DistanceSampleSeconds;
		if (distCheck)
			m_LastDistance = now;
		int nowS = EDZ_QUtil.NowSeconds();
		UpdateNPCs(now);
		if (m_RpcGuard)
			m_RpcGuard.Sweep(now);

		foreach (string uid, PlayerBase player : m_Online)
		{
			if (!player || !player.GetIdentity() || !player.IsAlive())
				continue;
			EDZ_QPlayerData pd;
			if (!m_Players.Find(uid, pd))
				continue;

			TickStashes(player, pd);
			if (m_TickCount % 5 == 0)
				EnsureSpawns(player, pd);

			// playtime (written to the stat in whole seconds)
			float pt;
			m_Playtime.Find(uid, pt);
			pt += m_Settings.TickSeconds;
			if (pt >= 60)
			{
				int whole = Math.Floor(pt);
				pd.AddStat(EDZ_QConst.STAT_PLAYTIME, whole);
				pt -= whole;
				MarkDirty(uid);
			}
			m_Playtime.Set(uid, pt);

			// distance (teleports and respawns ignored)
			if (distCheck)
			{
				vector last;
				vector cur = player.GetPosition();
				if (m_LastPos.Find(uid, last))
				{
					float d = vector.Distance(last, cur);
					if (d > 0.5 && d < 60 * m_Settings.DistanceSampleSeconds)
					{
						int di = Math.Round(d);
						pd.AddStat(EDZ_QConst.STAT_DISTANCE, di);
						MarkDirty(uid);
					}
				}
				m_LastPos.Set(uid, cur);
			}

			bool changed = false;
			for (int a = pd.Active.Count() - 1; a >= 0; a--)
			{
				EDZ_QActive act = pd.Active[a];
				EDZ_QQuestDef q = FindQuest(act.QuestID);
				if (!q)
				{
					if (m_ConfigBad)
						continue;   // a quest file did not load: keep the progress until the config is fixed
					RemoveStashes(pd.UID, act.QuestID, true);
					RemoveSpawns(pd.UID, act.QuestID);
					pd.Active.Remove(a);   // quest removed from the config
					changed = true;
					continue;
				}
				if (q.TimeLimitSeconds > 0 && nowS - act.AcceptedAt > q.TimeLimitSeconds)
				{
					Fail(player, pd, q, act, "tempo esgotado");
					continue;
				}
				for (int i = 0; i < q.Objectives.Count(); i++)
				{
					if (!IsObjectiveActive(q, act, i))
						continue;
					EDZ_QObjectiveDef o = q.Objectives[i];
					EDZ_QObjectiveProgress pr = act.Objectives[i];
					if (o.Type == EDZ_QConst.OBJ_TRAVEL)
					{
						if (vector.Distance(player.GetPosition(), o.Position) <= o.Radius)
						{
							Advance(player, pd, q, act, i, o.Count);
							break;
						}
					}
					else if (o.Type == EDZ_QConst.OBJ_COLLECT && invCheck)
					{
						int have = CountItems(player, o.Classes);
						if (have >= o.Count)
						{
							pr.Count = o.Count;
							Advance(player, pd, q, act, i, 0);
							break;
						}
						if (have != pr.Count)
						{
							pr.Count = have;
							changed = true;
							SendState(player);
						}
					}
					else if (o.Type == EDZ_QConst.OBJ_STAT && distCheck)
					{
						int grown = pd.GetStat(o.Stat) - pr.Start;
						if (grown >= o.Count)
						{
							pr.Count = o.Count;
							Advance(player, pd, q, act, i, 0);
							break;
						}
						if (grown != pr.Count)
						{
							pr.Count = grown;
							changed = true;
							SendState(player);
						}
					}
				}
			}
			if (changed)
				MarkDirty(uid);
			if (distCheck)
				CheckAchievements(player, pd);
		}

		if (now - m_LastSave >= m_Settings.StatSaveSeconds)
		{
			m_LastSave = now;
			SaveAll(false);
		}
	}

	void FlushPlaytime(string uid, EDZ_QPlayerData pd)
	{
		float pt;
		if (m_Playtime.Find(uid, pt) && pt >= 1)
		{
			int wholeSecs = Math.Floor(pt);
			pd.AddStat(EDZ_QConst.STAT_PLAYTIME, wholeSecs);
			m_Playtime.Set(uid, 0);
		}
	}

	// ---------------- achievements ----------------

	EDZ_QAchievementDef FindAchievement(string id)
	{
		foreach (EDZ_QAchievementDef fa : m_Achievements.Entries)
		{
			if (fa.ID == id)
				return fa;
		}
		return null;
	}

	// steps of a tiered medal this player has earned, 0 = none. The step is kept in Stats under medal_<ID>; a medal
	// earned before it was given steps has no such entry and counts as step 1.
	int TierOf(EDZ_QPlayerData pd, EDZ_QAchievementDef a)
	{
		if (!a.Tiered() || !pd.HasAchievement(a.ID))
			return 0;
		int n = pd.GetStat(a.TierKey());
		if (n < 1)
			n = 1;
		if (n > a.TierCount())
			n = a.TierCount();
		return n;
	}

	// nothing left to earn on this medal (a tiered medal goes on counting until its last step)
	bool MedalComplete(EDZ_QPlayerData pd, EDZ_QAchievementDef a)
	{
		if (a.Tiered())
			return TierOf(pd, a) >= a.TierCount();
		return pd.HasAchievement(a.ID);
	}

	// one RequiredAchievements entry: "id" = the medal, at any step; "id#3" = at least step 3 of a tiered medal
	bool AchievementMet(EDZ_QPlayerData pd, string entry)
	{
		int sep = entry.IndexOf("#");
		if (sep < 0)
			return pd.HasAchievement(entry);
		string id = entry.Substring(0, sep);
		int need = entry.Substring(sep + 1, entry.Length() - sep - 1).ToInt();
		if (!pd.HasAchievement(id))
			return false;
		if (need <= 1)
			return true;
		EDZ_QAchievementDef a = FindAchievement(id);
		if (!a)
			return false;
		return TierOf(pd, a) >= need;
	}

	void CheckAchievements(PlayerBase player, EDZ_QPlayerData pd)
	{
		foreach (EDZ_QAchievementDef a : m_Achievements.Entries)
		{
			if (a.Tiered())
			{
				// every step whose Threshold is reached, in order, each with its own pay
				int have = TierOf(pd, a);
				int count = pd.GetStat(a.CountKey());
				while (have < a.TierCount() && count >= a.TierThreshold(have + 1))
				{
					have++;
					GrantTier(player, pd, a, have);
				}
				continue;
			}
			if (pd.HasAchievement(a.ID))
				continue;
			if (pd.GetStat(a.CountKey()) < a.Threshold)
				continue;
			GrantAchievement(player, pd, a);
		}
	}

	// one step of a tiered medal: recorded, paid and announced. Steps are granted in order.
	void GrantTier(PlayerBase player, EDZ_QPlayerData pd, EDZ_QAchievementDef a, int tier)
	{
		if (tier < 1 || tier > a.TierCount() || TierOf(pd, a) >= tier)
			return;
		EDZ_QAchievementTier step = a.Tiers[tier - 1];
		if (!pd.HasAchievement(a.ID))
		{
			pd.Earned.Insert(a.ID);
			pd.AddStat(EDZ_QConst.STAT_ACHIEVEMENTS, 1);
		}
		pd.SetStat(a.TierKey(), tier);
		MarkDirty(pd.UID);
		string label = a.Name + " (" + a.TierName(tier) + ")";
		NotifyMedal(player, "Achievement unlocked", PNHNotificationMedText(a.Name) + " (" + a.TierName(tier) + ") - " + PNHNotificationMedText(a.Description), a, tier);
		if (step.Rewards)
			GiveRewards(player, pd, step.Rewards, label, null);
		AddExperience(player, pd, step.Experience, label);
		if (a.Announce && m_Settings.AnnounceAchievementsToAll)
			NotifyAll("Achievement", pd.Name + " unlocked " + label);
		if (m_Settings.WebhookOnAchievement)
			Webhook(":trophy: **" + pd.Name + "** unlocked **" + label + "** on " + m_Settings.WebhookServerName);
		Print("[EDZ_Quests] " + pd.Name + " unlocked achievement " + a.ID + " step " + tier.ToString() + " (" + a.TierName(tier) + ")");
	}

	// the medal's own texture beside the notification: the step's colour for a tiered medal. The colour twins of the
	// built-in medals ship inside this mod, so they are never looked up in an icon pack.
	void NotifyMedal(PlayerBase p, string title, string text, EDZ_QAchievementDef a, int tier)
	{
		if (!p || !p.GetIdentity())
			return;
		string icon = a.Icon;
		if (icon == "")
			icon = DefaultMedal(a.Stat);
		string tierIcon = a.TierIcon(tier);
		string base = m_Settings.IconPath;
		if (base == "" || EDZ_QMedals.Twin(icon, tierIcon, tier))
			base = EDZ_QConst.TEX;
		NotificationSystem.SendNotificationToPlayerIdentityExtended(p.GetIdentity(), 8, PNHNotificationTitle(title), text, base + EDZ_QMedals.Texture(icon, tierIcon, tier) + ".paa");
	}

	void GrantAchievement(PlayerBase player, EDZ_QPlayerData pd, EDZ_QAchievementDef a)
	{
		if (pd.HasAchievement(a.ID))
			return;
		{
			pd.Earned.Insert(a.ID);
			pd.AddStat(EDZ_QConst.STAT_ACHIEVEMENTS, 1);
			MarkDirty(pd.UID);
			Notify(player, "Achievement unlocked", PNHNotificationMedText(a.Name) + " - " + PNHNotificationMedText(a.Description));
			GiveRewards(player, pd, a.Rewards, a.Name, null);
			AddExperience(player, pd, a.Experience, a.Name);
			if (a.Announce && m_Settings.AnnounceAchievementsToAll)
				NotifyAll("Achievement", pd.Name + " unlocked " + a.Name);
			if (m_Settings.WebhookOnAchievement)
				Webhook(":trophy: **" + pd.Name + "** unlocked **" + a.Name + "** on " + m_Settings.WebhookServerName);
			Print("[EDZ_Quests] " + pd.Name + " unlocked achievement " + a.ID);
		}
	}

	// ---------------- experience and tiers ----------------

	int LevelForXP(int xp)
	{
		int lvl = 0;
		for (int i = 0; i < m_Settings.Levels.Count(); i++)
		{
			if (xp >= m_Settings.Levels[i].XP)
				lvl = i + 1;
		}
		return lvl;
	}

	int LevelOf(EDZ_QPlayerData pd)
	{
		return LevelForXP(pd.GetStat(EDZ_QConst.STAT_XP));
	}

	bool LevelMet(EDZ_QPlayerData pd, EDZ_QQuestDef q)
	{
		if (!m_Settings.EnableLevels || q.RequiredLevel <= 0)
			return true;
		return LevelOf(pd) >= q.RequiredLevel;
	}

	// ---------------- Expansion Hardline reputation (optional, see EDZ_QuestHardline.c) ----------------

	// true while the two Hardline quest fields mean something: that mod is loaded and its reputation is switched on.
	// Loaded but switched off is said once per config load, because the owner clearly expected it to work.
	bool HardlineInUse()
	{
		if (EDZ_QHardline.Active())
			return true;
		if (m_HardlineQuests > 0 && EDZ_QHardline.Loaded() && !m_HardlineWarned)
		{
			m_HardlineWarned = true;
			Print("[EDZ_Quests] WARNING Expansion Hardline is loaded but UseReputation is 0 in its settings: no reputation is paid and RequiredHardlineReputation is ignored (those quests are open)");
		}
		return false;
	}

	// the reputation Hardline holds for this player right now, 0 when there is none to read
	int HardlineOf(EDZ_QPlayerData pd)
	{
		return EDZ_QHardline.Get(FindOnline(pd.UID));
	}

	bool HardlineMet(EDZ_QPlayerData pd, EDZ_QQuestDef q)
	{
		if (q.RequiredHardlineReputation <= 0 || !HardlineInUse())
			return true;
		return HardlineOf(pd) >= q.RequiredHardlineReputation;
	}

	// pays (or with a minus number takes away) Hardline reputation and tells the player what really changed: Hardline
	// keeps the total inside its own limits. Does nothing without Hardline.
	void AddHardlineReputation(PlayerBase player, int amount, string source)
	{
		if (amount == 0 || !player || !HardlineInUse())
			return;
		int before = EDZ_QHardline.Get(player);
		int after = EDZ_QHardline.Add(player, amount);
		int change = after - before;
		if (change == 0)
			return;
		string line = "+" + change.ToString();
		if (change < 0)
			line = change.ToString();
		line += " de reputação";
		if (source != "")
			line += " for " + source;
		line += " (agora " + after.ToString() + ")";
		NotifyWith(player, "Reputation", line, "ico_achieve");   // the laurel: not the icon experience uses
	}

	string LevelTitle(int lvl)
	{
		string t = "Tier " + lvl.ToString();
		if (lvl > 0 && lvl <= m_Settings.Levels.Count() && m_Settings.Levels[lvl - 1].Name != "")
			t += " - " + m_Settings.Levels[lvl - 1].Name;
		return t;
	}

	// total XP needed for the tier after lvl, -1 at the top
	int NextLevelXP(int lvl)
	{
		if (lvl >= m_Settings.Levels.Count())
			return -1;
		return m_Settings.Levels[lvl].XP;
	}

	// adds (or removes) experience, tells the player, hands out tier rewards; the caller saves
	void AddExperience(PlayerBase player, EDZ_QPlayerData pd, int amount, string source)
	{
		if (!m_Settings.EnableLevels || amount == 0)
			return;
		int before = LevelOf(pd);
		int total = pd.AddStat(EDZ_QConst.STAT_XP, amount);
		if (total < 0)
		{
			pd.AddStat(EDZ_QConst.STAT_XP, -total);
			total = 0;
		}
		MarkDirty(pd.UID);
		int after = LevelForXP(total);
		if (amount > 0)
		{
			string line = "+" + amount.ToString() + " XP";
			if (source != "")
				line += " for " + source;
			int next = NextLevelXP(after);
			if (next > 0)
			{
				int more = next - total;
				line += " (" + more.ToString() + " to " + LevelTitle(after + 1) + ")";
			}
			Notify(player, "Experience", line);
		}
		for (int lvl = before + 1; lvl <= after; lvl++)
		{
			string title = LevelTitle(lvl);
			string badge = "mk_levelup";
			if (lvl <= 10)
				badge = "tier_" + lvl.ToString();
			NotifyWith(player, "Tier up", "Você alcançou " + title + ".", badge);
			GiveRewards(player, pd, m_Settings.Levels[lvl - 1].Rewards, title, null);
			if (m_Settings.AnnounceLevelsToAll)
				NotifyAll("Tier up", pd.Name + " reached " + title);
			if (m_Settings.WebhookOnLevelUp)
				Webhook(":star: **" + pd.Name + "** reached **" + title + "** on " + m_Settings.WebhookServerName);
			Print("[EDZ_Quests] " + pd.Name + " reached tier " + lvl.ToString() + " (" + total.ToString() + " xp)");
		}
		if (after < before)
			Notify(player, "Tier", "Você está agora em " + LevelTitle(after) + ".");
	}

	// ---------------- messaging ----------------

	// the texture shown next to a notification, by what it is about (an empty icon renders as a red square)
	string NotifyIcon(string title)
	{
		string t = EDZ_QUtil.Lower(title);
		string icon = "mk_quest_active";
		if (t.Contains("tier") || t.Contains("experience"))
			icon = "mk_levelup";
		else if (t.Contains("achievement"))
			icon = "medal_compass";
		else if (t.Contains("complete") || t.Contains("collected"))
			icon = "mk_done";
		else if (t.Contains("accepted"))
			icon = "mk_quest_available";
		else if (t.Contains("reward") || t.Contains("received") || t.Contains("vehicle"))
			icon = "mk_obj_collect";
		else if (t.Contains("failed") || t.Contains("abandoned"))
			icon = "mk_failed";
		string base = m_Settings.IconPath;
		if (base == "")
			base = EDZ_QConst.TEX;
		return base + icon + ".paa";
	}

	string PNHNotificationTitle(string title)
	{
		if (title == "Reward")
			return "Recompensa";
		if (title == "Quest accepted")
			return "Missão aceita";
		if (title == "Received")
			return "Recebido";
		if (title == "Reward to choose")
			return "Recompensa à escolha";
		if (title == "Quest complete")
			return "Missão concluída";
		if (title == "Vehicle waiting")
			return "Veículo aguardando retirada";
		if (title == "Reward waiting")
			return "Recompensa aguardando retirada";
		if (title == "Quest failed")
			return "Missão fracassada";
		if (title == "Quest abandoned")
			return "Missão abandonada";
		if (title == "Vehicle still waiting")
			return "Veículo ainda aguardando retirada";
		if (title == "Rewards collected")
			return "Recompensas coletadas";
		if (title == "Achievement unlocked")
			return "Conquista desbloqueada";
		if (title == "Experience")
			return "Experiência";
		if (title == "Tier up")
			return "Novo nível";
		if (title == "Tier")
			return "Nível";
		if (title == "Reputation")
			return "Reputação";
		return title;
	}

	string PNHNotificationMedText(string value)
	{
		if (value == "First Blood")
			return "Primeiro Sangue";
		if (value == "Kill your first infected.")
			return "Elimine seu primeiro infectado.";
		if (value == "Hundred Club")
			return "Clube dos Cem";
		if (value == "Kill one hundred infected.")
			return "Elimine cem infectados.";
		if (value == "Big Game")
			return "Grande Caçador";
		if (value == "Kill twenty five animals.")
			return "Abata 25 animais.";
		if (value == "Marathon")
			return "Maratona";
		if (value == "Travel forty two kilometres.")
			return "Percorra 42 quilômetros.";
		if (value == "Walk forty two kilometres.")
			return "Caminhe 42 quilômetros.";
		if (value == "A Full Day")
			return "Um Dia Inteiro";
		if (value == "Survive twenty four hours of play time.")
			return "Sobreviva 24 horas de jogo.";
		if (value == "Handy")
			return "Habilidoso";
		if (value == "Craft ten things.")
			return "Fabrique dez itens.";
		if (value == "Angler")
			return "Pescador";
		if (value == "Reel in five fish.")
			return "Pesque cinco peixes.";
		if (value == "Errand Runner")
			return "Mensageiro";
		if (value == "Complete ten quests.")
			return "Conclua dez missões.";
		if (value == "Petrolhead")
			return "Motorista";
		if (value == "Drive five different vehicles.")
			return "Dirija cinco veículos diferentes.";
		if (value == "Nine Lives")
			return "Nove Vidas";
		if (value == "Die nine times. It happens.")
			return "Morra nove vezes. Acontece.";
		if (value == "Wolf Pack")
			return "Alcateia";
		if (value == "Kill ten wolves.")
			return "Abata dez lobos.";
		return value;
	}

	void Notify(PlayerBase p, string title, string text)
	{
		if (!p || !p.GetIdentity())
			return;
		NotificationSystem.SendNotificationToPlayerIdentityExtended(p.GetIdentity(), 8, PNHNotificationTitle(title), text, NotifyIcon(title));
	}

	// a notification with a named texture from the icon set (tier badges)
	void NotifyWith(PlayerBase p, string title, string text, string icon)
	{
		if (!p || !p.GetIdentity())
			return;
		string base = m_Settings.IconPath;
		if (base == "")
			base = EDZ_QConst.TEX;
		NotificationSystem.SendNotificationToPlayerIdentityExtended(p.GetIdentity(), 8, PNHNotificationTitle(title), text, base + icon + ".paa");
	}

	void NotifyAll(string title, string text)
	{
		array<Man> players = new array<Man>;
		GetGame().GetPlayers(players);
		foreach (Man m : players)
		{
			PlayerBase pb = PlayerBase.Cast(m);
			if (pb)
				Notify(pb, title, text);
		}
	}

	void Webhook(string content)
	{
		string url = m_Settings.DiscordWebhookUrl;
		if (url == "")
			return;
		int idx = url.IndexOf("/webhooks/");
		if (idx < 0)
		{
			Print("[EDZ_Quests] DiscordWebhookUrl does not look like a webhook url");
			return;
		}
		string baseUrl = url.Substring(0, idx + 10);
		string path = url.Substring(idx + 10, url.Length() - idx - 10);
		RestApi api = GetRestApi();
		if (!api)
			api = CreateRestApi();
		RestContext rc = api.GetRestContext(baseUrl);
		rc.SetHeader("application/json");
		rc.POST(new EDZ_QRestCallback, path, "{\"content\":\"" + EDZ_QUtil.JsonEscape(content) + "\"}");
	}

	void Voice(EDZ_QNPCDef npc, string soundSet)
	{
		if (!npc || soundSet == "" || !m_Settings.EnableVoice)
			return;
		foreach (string uid, PlayerBase p : m_Online)
		{
			if (!p || !p.GetIdentity())
				continue;
			if (vector.Distance(p.GetPosition(), npc.Position) <= m_Settings.VoiceDistance)
				Send(p, EDZ_QConst.S2C_VOICE, soundSet + "|" + npc.ID);
		}
	}

	// network strings in an RPC are size-limited, so anything longer than CHUNK_SIZE goes as numbered parts
	void Send(PlayerBase p, int sub, string json)
	{
		if (!p || !p.GetIdentity())
			return;
		int size = EDZ_QConst.CHUNK_SIZE;
		if (json.Length() <= size)
		{
			GetGame().RPCSingleParam(p, EDZ_QConst.RPC_ID, new Param2<int, string>(sub, json), true, p.GetIdentity());
			return;
		}
		int total = (json.Length() + size - 1) / size;
		for (int i = 0; i < total; i++)
		{
			int len = size;
			if (i * size + len > json.Length())
				len = json.Length() - i * size;
			string part = sub.ToString() + "|" + i.ToString() + "|" + total.ToString() + "|" + json.Substring(i * size, len);
			GetGame().RPCSingleParam(p, EDZ_QConst.RPC_ID, new Param2<int, string>(EDZ_QConst.S2C_CHUNK, part), true, p.GetIdentity());
		}
	}

	void SendMessage(PlayerBase p, string text)
	{
		Send(p, EDZ_QConst.S2C_MESSAGE, text);
	}

	// ---------------- payloads ----------------

	EDZ_QObjectiveInfo ObjectiveInfo(EDZ_QQuestDef q, EDZ_QActive act, int i)
	{
		EDZ_QObjectiveDef o = q.Objectives[i];
		EDZ_QObjectiveInfo info = new EDZ_QObjectiveInfo;
		info.Index = i;
		info.Type = o.Type;
		info.Text = o.Text;
		info.Target = o.Count;
		if (act)
		{
			info.Count = act.Objectives[i].Count;
			info.Done = act.Objectives[i].Done;
			info.Active = IsObjectiveActive(q, act, i);
		}
		if (o.Hidden && act && !info.Done && !info.Active)
			info.Text = "???";
		if (o.Type == EDZ_QConst.OBJ_TALK)
		{
			EDZ_QNPCDef n = FindNPC(o.NPC);
			if (n && o.Marker)
			{
				info.HasPos = true;
				info.Pos = n.Position;
				info.Radius = 5;
			}
		}
		else if (o.Type == EDZ_QConst.OBJ_STASH && act && act.Objectives[i].StashPos != vector.Zero && o.Marker)
		{
			info.HasPos = true;
			info.Pos = act.Objectives[i].StashPos;
			info.Radius = o.Radius;
		}
		else if (o.HasPosition() && o.Marker)
		{
			info.HasPos = true;
			info.Pos = o.Position;
			info.Radius = o.Radius;
		}
		return info;
	}

	// medal for an achievement that names no Icon
	string DefaultMedal(string stat)
	{
		if (stat == EDZ_QConst.STAT_KILLS_INFECTED || stat == EDZ_QConst.STAT_DEATHS)
			return "medal_skull";
		if (stat == EDZ_QConst.STAT_DISTANCE)
			return "medal_boot";
		if (stat == EDZ_QConst.STAT_FISH)
			return "medal_fish";
		if (stat == EDZ_QConst.STAT_VEHICLES)
			return "medal_wheel";
		if (stat == EDZ_QConst.STAT_CRAFTS || stat == EDZ_QConst.STAT_ACTIONS)
			return "medal_tools";
		if (stat == EDZ_QConst.STAT_KILLS_AI || stat == EDZ_QConst.STAT_KILLS_PLAYER || stat == EDZ_QConst.STAT_KILLS_TOTAL || stat == EDZ_QConst.STAT_KILLS_ANIMAL)
			return "medal_rifles";
		if (stat == EDZ_QConst.STAT_PLAYTIME)
			return "medal_hourglass";
		return "medal_compass";
	}

	string RepeatText(EDZ_QQuestDef q)
	{
		if (q.Repeat == "daily")
			return "Daily";
		if (q.Repeat == "weekly")
			return "Weekly";
		if (q.Repeat == "cooldown")
			return "Every " + EDZ_QUtil.Duration(q.CooldownSeconds);
		if (q.Repeat == "always")
			return "Repeatable";
		return "";
	}

	EDZ_QRewardInfo RewardInfo(EDZ_QItem item)
	{
		EDZ_QRewardInfo rw = new EDZ_QRewardInfo;
		rw.ClassName = item.ClassName;
		rw.Name = EDZ_QUtil.DisplayName(item.ClassName);
		rw.Quantity = item.Quantity;
		return rw;
	}

	// full = the card (description, dialogue, objectives, reward items); otherwise the light list entry the menu opens with
	EDZ_QQuestInfo QuestInfo(EDZ_QPlayerData pd, EDZ_QQuestDef q, EDZ_QNPCDef npc, bool full = true)
	{
		EDZ_QQuestInfo info = new EDZ_QQuestInfo;
		info.ID = q.ID;
		info.Name = q.Name;
		info.Category = q.Category;
		info.Full = full;
		// a real choice travels as its own list; a list no longer than the picks is paid in full and shown with the rewards
		int choicePicks = q.ChoicePicks();
		info.RewardCount = q.Rewards.Count();
		if (choicePicks > 0)
		{
			info.ChoiceCount = q.RewardChoices.Count();
			info.ChoicePicks = choicePicks;
		}
		else if (q.RewardChoices)
			info.RewardCount += q.RewardChoices.Count();
		if (full)
		{
			info.Description = Fill(q.Description, pd.Name, NPCName(q.GiverNPC));
			if (q.StartItems.Count() > 0)
				info.Description += "\nVocê recebe: " + EDZ_QUtil.ItemSummary(q.StartItems);
		}
		info.State = QuestState(pd, q);
		if (full && info.State == EDZ_QConst.ST_AVAILABLE && q.TimeLimitSeconds > 0)
			info.Description += "\nPrazo para concluir: " + EDZ_QUtil.Duration(q.TimeLimitSeconds);
		info.GiverName = NPCName(q.GiverNPC);
		info.TurnInName = NPCName(q.TurnIn());
		info.RepeatText = RepeatText(q);
		info.RewardSummary = EDZ_QUtil.ItemSummary(q.Rewards);
		if (choicePicks > 0)
			info.RewardSummary += " + sua escolha de " + choicePicks.ToString() + " entre " + q.RewardChoices.Count().ToString();
		if (m_Settings.EnableLevels)
		{
			info.Experience = q.Experience;
			if (info.Experience <= 0)
				info.Experience = m_Settings.DefaultExperience;
			info.RequiredLevel = q.RequiredLevel;
		}
		// Hardline reputation is only put on the card where it will really be paid and checked
		if ((q.HardlineReputation != 0 || q.RequiredHardlineReputation > 0) && HardlineInUse())
		{
			info.HardlineReputation = q.HardlineReputation;
			info.RequiredHardlineReputation = q.RequiredHardlineReputation;
		}
		if (full)
		{
			foreach (EDZ_QItem ri : q.Rewards)
				info.RewardItems.Insert(RewardInfo(ri));
			if (q.RewardChoices)
			{
				foreach (EDZ_QItem rc : q.RewardChoices)
				{
					if (choicePicks > 0)
						info.ChoiceItems.Insert(RewardInfo(rc));
					else
						info.RewardItems.Insert(RewardInfo(rc));
				}
			}
		}
		info.CanAbandon = q.AbandonAllowed;
		info.CancelOnDeath = q.CancelOnDeath;
		if (npc)
		{
			info.HereGiver = (q.GiverNPC == npc.ID);
			info.HereTurnIn = (q.TurnIn() == npc.ID || q.TurnIn() == "any");
		}
		EDZ_QActive act = pd.FindActive(q.ID);
		if (act && q.TimeLimitSeconds > 0)
			info.TimeLeft = Math.Max(0, q.TimeLimitSeconds - (EDZ_QUtil.NowSeconds() - act.AcceptedAt));
		if (info.State == EDZ_QConst.ST_DONE)
			info.AvailableIn = AvailableIn(pd, q);
		if (!full)
			return info;
		if (info.State == EDZ_QConst.ST_AVAILABLE || info.State == EDZ_QConst.ST_LOCKED || info.State == EDZ_QConst.ST_DONE)
			info.Dialogue = q.AcceptText;
		else if (info.State == EDZ_QConst.ST_ACTIVE)
			info.Dialogue = q.ProgressText;
		else
			info.Dialogue = q.CompleteText;
		info.Dialogue = Fill(info.Dialogue, pd.Name, NPCName(q.GiverNPC));
		for (int i = 0; i < q.Objectives.Count(); i++)
		{
			EDZ_QObjectiveInfo oi = ObjectiveInfo(q, act, i);
			oi.Text = Fill(oi.Text, pd.Name, NPCName(q.GiverNPC));
			info.Objectives.Insert(oi);
		}
		return info;
	}

	// which quests a menu lists: everything active or ready, plus what this NPC gives (journal: active + locked-but-visible next steps)
	void SendMenu(PlayerBase player, EDZ_QNPCDef npc, string status)
	{
		EDZ_QPlayerData pd = GetData(player);
		if (!pd)
			return;
		EDZ_QMenuData d = new EDZ_QMenuData;
		if (npc)
		{
			d.NpcID = npc.ID;
			d.NpcName = npc.Name;
			d.Greeting = Fill(npc.Greeting, pd.Name, npc.Name);
		}
		else
		{
			d.NpcName = "Diário";
			d.Greeting = "Suas missões, conquistas e registros.";
		}
		d.IsAdmin = IsAdminPlayer(player);
		d.Status = status;
		d.Tracked = pd.Tracked;
		d.Levels = m_Settings.EnableLevels;
		if (d.Levels)
		{
			d.XP = pd.GetStat(EDZ_QConst.STAT_XP);
			d.Level = LevelForXP(d.XP);
			d.LevelName = LevelTitle(d.Level);
			d.NextXP = NextLevelXP(d.Level);
			d.LevelXP = 0;
			if (d.Level > 0)
				d.LevelXP = m_Settings.Levels[d.Level - 1].XP;
			if (d.NextXP > 0)
				d.NextLevelName = LevelTitle(d.Level + 1);
			if (!npc)
				d.Greeting = d.LevelName + " com " + d.XP.ToString() + " XP. Suas missões, conquistas e registros.";
		}
		if (m_HardlineQuests > 0 && HardlineInUse())
		{
			d.Hardline = true;
			d.HardlineReputation = EDZ_QHardline.Get(player);
		}
		foreach (EDZ_QQuestDef q : m_Quests.Quests)
		{
			bool active = pd.FindActive(q.ID) != null;
			bool show = active;
			if (!show && npc && q.GiverNPC == npc.ID)
			{
				if (q.Hidden)
					show = PrereqsMet(pd, q);
				else
					show = true;
			}
			// the journal lists only what the player holds (0.8.9): the givers are on the map, the quests are found there
			if (!show)
				continue;
			d.Quests.Insert(QuestInfo(pd, q, npc, false));
		}
		// achievements travel separately (S2C_ACH) when the tab is opened; the menu payload stays small
		for (int pi = 0; pi < pd.Pending.Count(); pi++)
		{
			EDZ_QPendingReward pr = pd.Pending[pi];
			d.Pending.Insert(pr.Summary());
			if (!pr.IsChoice())
				continue;
			// a choice still to make: the options travel with the menu so the picker can open at once
			EDZ_QChoiceInfo pc = new EDZ_QChoiceInfo;
			pc.Index = pi;
			pc.Source = pr.Source;
			pc.Picks = pr.ChoicePicks();
			foreach (EDZ_QItem pci : pr.Choices)
				pc.Items.Insert(RewardInfo(pci));
			d.PendingChoices.Insert(pc);
		}
		foreach (EDZ_QStat st : pd.Stats)
		{
			// bookkeeping keys are not part of the player's record: vehicles driven, a filtered medal's own count, a medal's step
			if (st.Key.IndexOf("drove_") == 0 || st.Key.IndexOf("ach_") == 0 || st.Key.IndexOf("medal_") == 0)
				continue;
			d.Stats.Insert(st);
		}
		string json = EDZ_QJson<EDZ_QMenuData>.Save(d);
		Send(player, EDZ_QConst.S2C_MENU, json);
	}

	// AL-06: the client may ask for any quest id, so the server decides what that player may see. The card of a quest
	// in progress is always allowed (journal, tracker); any other card needs the quest's own giver in front of the
	// player, and a Hidden quest stays hidden until its prerequisites are met - the same rule the menu already uses.
	bool QuestCardVisible(EDZ_QPlayerData pd, EDZ_QQuestDef q, EDZ_QNPCDef npc)
	{
		if (!pd || !q)
			return false;
		if (pd.FindActive(q.ID))
			return true;
		// a quest this player already finished is part of his record: its card stays readable (stale menu entry,
		// repeatable quest, future history view), and nothing in it is new to him
		if (pd.FindCompleted(q.ID))
			return true;
		if (!npc || q.GiverNPC != npc.ID)
			return false;
		return !q.Hidden || PrereqsMet(pd, q);
	}
	// the full card of one quest (C2S_CARD): fetched by the client when the quest is selected
	void SendCard(PlayerBase player, string questId)
	{
		EDZ_QPlayerData pd = GetData(player);
		EDZ_QQuestDef q = FindQuest(questId);
		if (!pd || !q)
			return;
		EDZ_QNPCDef npc = NearestNPC(player.GetPosition());
		if (!QuestCardVisible(pd, q, npc))
			return;
		Send(player, EDZ_QConst.S2C_CARD, EDZ_QJson<EDZ_QQuestInfo>.Save(QuestInfo(pd, q, npc, true)));
	}

	// the medal list (C2S_ACH): fetched by the client when the Achievements tab opens
	void SendAchievements(PlayerBase player)
	{
		EDZ_QPlayerData pd = GetData(player);
		if (!pd)
			return;
		EDZ_QAchList list = new EDZ_QAchList;
		foreach (EDZ_QAchievementDef a : m_Achievements.Entries)
		{
			if (a.Hidden && !pd.HasAchievement(a.ID))
				continue;
			list.AchievementInfos.Insert(AchInfo(pd, a));
		}
		Send(player, EDZ_QConst.S2C_ACH, EDZ_QJson<EDZ_QAchList>.Save(list));
	}

	// one medal as the Achievements tab shows it to this player
	EDZ_QAchievementInfo AchInfo(EDZ_QPlayerData pd, EDZ_QAchievementDef a)
	{
		EDZ_QAchievementInfo ai = new EDZ_QAchievementInfo;
		ai.ID = a.ID;
		ai.Name = a.Name;
		ai.Description = a.Description;
		ai.Category = a.Category;
		ai.Threshold = a.Threshold;
		ai.Done = pd.HasAchievement(a.ID);
		ai.RewardSummary = EDZ_QUtil.ItemSummary(a.Rewards);
		if (a.Tiered())
		{
			// the bar runs to the step being worked on (the last one, full, when all are earned); an older
			// client shows the medal as earned from the first step on
			int steps = a.TierCount();
			int got = TierOf(pd, a);
			int working = got + 1;
			if (working > steps)
				working = steps;
			int shown = got;
			if (shown < 1)
				shown = 1;
			ai.Tiers = steps;
			ai.Tier = got;
			ai.TierName = a.TierName(got);
			if (got < steps)
				ai.NextName = a.TierName(working);
			ai.TierIcon = a.TierIcon(shown);
			ai.Threshold = a.TierThreshold(working);
			ai.Done = got >= 1;
			ai.RewardSummary = EDZ_QUtil.ItemSummary(a.Tiers[working - 1].Rewards);
		}
		ai.Progress = pd.GetStat(a.CountKey());
		if (ai.Progress > ai.Threshold)
			ai.Progress = ai.Threshold;
		ai.Icon = a.Icon;
		if (ai.Icon == "")
			ai.Icon = DefaultMedal(a.Stat);
		return ai;
	}

	void SendState(PlayerBase player)
	{
		EDZ_QPlayerData pd = GetData(player);
		if (!pd)
			return;
		EDZ_QStateData s = new EDZ_QStateData;
		s.Tracked = pd.Tracked;
		s.HudTracker = m_Settings.ShowHudTracker;
		s.HudMarker = m_Settings.ShowHudMarker;
		s.MapMarkers = m_Settings.ShowMapMarkers;
		s.IconPath = m_Settings.IconPath;
		foreach (EDZ_QActive act : pd.Active)
		{
			EDZ_QQuestDef q = FindQuest(act.QuestID);
			if (!q)
				continue;
			EDZ_QStateQuest sq = new EDZ_QStateQuest;
			sq.ID = q.ID;
			sq.Name = q.Name;
			sq.PNHAcceptedAt = act.AcceptedAt;
			if (q.TimeLimitSeconds > 0)
				sq.PNHTimeLeft = Math.Max(0, q.TimeLimitSeconds - (EDZ_QUtil.NowSeconds() - act.AcceptedAt));
			sq.Complete = AllDone(q, act);
			for (int i = 0; i < q.Objectives.Count(); i++)
			{
				EDZ_QObjectiveInfo so = ObjectiveInfo(q, act, i);
				so.Text = Fill(so.Text, pd.Name, NPCName(q.GiverNPC));
				sq.Objectives.Insert(so);
			}
			if (sq.Complete && q.TurnIn() != "")
			{
				EDZ_QObjectiveInfo back = new EDZ_QObjectiveInfo;
				back.Index = 99;
				back.Type = EDZ_QConst.OBJ_TALK;
				back.Text = "Retorne a " + NPCName(q.TurnIn());
				back.Target = 1;
				back.Active = true;
				EDZ_QNPCDef tn = FindNPC(q.TurnIn());
				if (tn)
				{
					back.HasPos = true;
					back.Pos = tn.Position;
					back.Radius = 5;
				}
				sq.Objectives.Insert(back);
			}
			s.Quests.Insert(sq);
		}
		// quest givers for the map: who has something new for this player, who is waiting for a hand-in
		foreach (EDZ_QNPCDef nd : m_NPCs.NPCs)
		{
			if (!NpcVisibleTo(pd, nd))
				continue;
			EDZ_QNpcMark nm = new EDZ_QNpcMark;
			nm.Name = nd.Name;
			nm.Pos = nd.Position;
			nm.Kind = "npc";
			foreach (EDZ_QQuestDef gq : m_Quests.Quests)
			{
				EDZ_QActive ga = pd.FindActive(gq.ID);
				if (ga && AllDone(gq, ga) && (gq.TurnIn() == nd.ID || gq.TurnIn() == "any"))
				{
					nm.Kind = "turnin";
					break;
				}
				string gwhy;
				if (!ga && gq.GiverNPC == nd.ID && !gq.Hidden && CanTake(pd, gq, gwhy))
					nm.Kind = "available";
			}
			s.Npcs.Insert(nm);
		}
		s.Spots = GiverSpots();
		Send(player, EDZ_QConst.S2C_STATE, EDZ_QJson<EDZ_QStateData>.Save(s));
	}

	// MapMarker rule for the map: always, never, or discovered (talked to, handing in there, or completed one it gave)
	bool NpcVisibleTo(EDZ_QPlayerData pd, EDZ_QNPCDef nd)
	{
		string mode = EDZ_QUtil.Lower(nd.MapMarker);
		if (mode == "never")
			return false;
		if (mode != "discovered")
			return true;
		if (pd.Met.Find(nd.ID) >= 0)
			return true;
		foreach (EDZ_QActive a : pd.Active)
		{
			EDZ_QQuestDef aq = FindQuest(a.QuestID);
			if (aq && aq.TurnIn() == nd.ID)
				return true;
		}
		foreach (EDZ_QCompleted c : pd.Completed)
		{
			EDZ_QQuestDef cq = FindQuest(c.QuestID);
			if (cq && cq.GiverNPC == nd.ID)
				return true;
		}
		return false;
	}

	// ---------------- RPC from clients ----------------

	override void OnRPC(PlayerBase player, PlayerIdentity sender, ParamsReadContext ctx)
	{
		// identity first: none of these checks needs the payload, and a forged or misaddressed message is dropped
		// before a single byte of it is read
		if (!player || !sender || !player.GetIdentity())
			return;
		// A client can address any networked object, so the body that received the message is not proof of who is
		// acting: only the sender counts. A message aimed at another player's body (or at anything that is not the
		// sender's own player) is dropped before any state is read or changed.
		string uid = sender.GetId();
		if (uid == "" || uid != player.GetIdentity().GetId())
			return;
		PlayerBase online;
		if (!m_Online.Find(uid, online))
			return;
		// a respawn creates a new body for the same uid and the engine only calls InvokeOnConnect on connect and on
		// the first ready: the uid is rebound to the body that proved the identity, instead of muting the player
		if (online != player)
			m_Online.Set(uid, player);
		Param2<int, string> p = new Param2<int, string>(0, "");
		if (!ctx.Read(p))
			return;
		int sub = p.param1;
		string arg = p.param2;
		// after identity, before any work: a flood spends its own budget and the dropped requests are not answered
		if (!m_RpcGuard)
			m_RpcGuard = new EDZ_QRpcGuard;
		if (!m_RpcGuard.Allow(uid, sub, arg, GetGame().GetTickTime()))
			return;
		if (sub == EDZ_QConst.C2S_OPEN)
		{
			if (arg == "journal")
			{
				if (m_Settings.EnableJournalKey)
					SendMenu(player, null, "");
				else
					SendMessage(player, "A tecla do diário está desativada neste servidor. Fale com um NPC de missões.");
				return;
			}
			EDZ_QNPCDef npc = NearestNPC(player.GetPosition());
			if (arg == "refresh")
			{
				// an open menu asking for fresh data: no greeting, voice line or engage
				SendMenu(player, npc, "");
				return;
			}
			if (!npc)
			{
				SendMessage(player, "Nenhum NPC de missões ao alcance.");
				return;
			}
			EDZ_QPlayerData pd = GetData(player);
			if (pd)
			{
				if (pd.Met.Find(npc.ID) < 0)
				{
					pd.Met.Insert(npc.ID);
					MarkDirty(pd.UID);
				}
				Engage(player, npc);
				OnTalk(player, pd, npc);
				Voice(npc, npc.GreetingSound);
				NpcGreet(npc, player);
			}
			SendMenu(player, npc, "");
		}
		else if (sub == EDZ_QConst.C2S_CLOSE)
		{
			Disengage(player.GetIdentity().GetId());
		}
		else if (sub == EDZ_QConst.C2S_CARD)
		{
			SendCard(player, arg);
		}
		else if (sub == EDZ_QConst.C2S_ACH)
		{
			SendAchievements(player);
		}
		else if (sub == EDZ_QConst.C2S_ACCEPT)
		{
			EDZ_QNPCDef an = NearestNPC(player.GetPosition());
			if (!an)
			{
				SendMessage(player, "Nenhum NPC de missões ao alcance.");
				return;
			}
			// AL-06: a quest this player cannot see cannot be accepted either, and the refusal names no NPC and no level
			EDZ_QQuestDef aq = FindQuest(arg);
			if (aq && !QuestCardVisible(GetData(player), aq, an))
			{
				SendMessage(player, "Essa missão não está disponível aqui.");
				return;
			}
			Accept(player, arg, an, false);
		}
		else if (sub == EDZ_QConst.C2S_TURNIN)
		{
			// "<quest id>", or "<quest id>|<i>,<j>" when the player picked from the quest's RewardChoices
			string turnInId = arg;
			array<int> turnInPicks;
			int turnInBar = arg.LastIndexOf("|");
			if (turnInBar > 0 && !FindQuest(arg))
			{
				turnInId = arg.Substring(0, turnInBar);
				turnInPicks = ParsePicks(arg.Substring(turnInBar + 1, arg.Length() - turnInBar - 1));
			}
			TurnIn(player, turnInId, NearestNPC(player.GetPosition()), turnInPicks);
		}
		else if (sub == EDZ_QConst.C2S_ABANDON)
		{
			Abandon(player, arg);
		}
		else if (sub == EDZ_QConst.C2S_TRACK)
		{
			Track(player, arg);
		}
		else if (sub == EDZ_QConst.C2S_CLAIM)
		{
			Claim(player, arg);
		}
		else if (sub == EDZ_QConst.C2S_ADMIN)
		{
			// the body was already proven to be the sender's own player above, so this reads the sender's identity
			if (!IsAdminPlayer(player))
			{
				SendMessage(player, "Apenas administradores.");
				return;
			}
			Admin(player, arg);
		}
	}

	// "list" | "reload" | "reset <who> <quest|all>" | "give <who> <quest>" | "complete <who> <quest>" | "stats <who>" | "achieve <who> <id>"
	void Admin(PlayerBase player, string arg)
	{
		// defence in depth: the caller already checked the sender, and this is the identity that decides
		if (!player || !player.GetIdentity() || !IsAdminPlayer(player))
			return;
		TStringArray parts = new TStringArray;
		arg.Split(" ", parts);
		if (parts.Count() == 0)
			return;
		string cmd = EDZ_QUtil.Lower(parts[0]);
		if (cmd == "list")
		{
			string res = "";
			foreach (string uid, PlayerBase op : m_Online)
			{
				EDZ_QPlayerData opd;
				if (!op || !op.GetIdentity() || !m_Players.Find(uid, opd))
					continue;
				res += op.GetIdentity().GetName() + " [" + uid + "]: ";
				foreach (EDZ_QActive act : opd.Active)
					res += act.QuestID + " ";
				res += "| done " + opd.Completed.Count().ToString() + ", ach " + opd.Earned.Count().ToString() + "\n";
			}
			if (res == "")
				res = "Nenhum jogador online.";
			SendMessage(player, res);
			return;
		}
		if (cmd == "reload")
		{
			// reload rebuilds the NPCs and the object sets: one every 10 s is plenty, even for an admin
			float reloadNow = GetGame().GetTickTime();
			if (reloadNow - m_LastReload < 10.0)
			{
				SendMessage(player, "Aguarde alguns segundos antes de recarregar novamente.");
				return;
			}
			m_LastReload = reloadNow;
			LoadConfig();
			ArmTick();
			SpawnNPCs();
			ClearObjectSets();
			RecountObjectSets();
			foreach (string ruid, PlayerBase rp : m_Online)
			{
				EDZ_QPlayerData rpd;
				if (m_Players.Find(ruid, rpd))
					Reconcile(rpd);
				SendState(rp);
			}
			string badNote = "";
			if (m_ConfigBad)
				badNote = " WARNING: a JSON file failed to load, its previous content is kept (see the RPT).";
			SendMenu(player, NearestNPC(player.GetPosition()), "Configuração recarregada: " + m_Quests.Quests.Count().ToString() + " missões, " + m_NPCs.NPCs.Count().ToString() + " NPCs, " + m_Achievements.Entries.Count().ToString() + " conquistas." + badNote);
			return;
		}
		if (cmd == "export")
		{
			if (parts.Count() < 2)
			{
				SendMessage(player, "Usage: export <quest id|all> - writes quests to profiles/EDZ_Quests/Quests/<id>.json");
				return;
			}
			int ex = ExportQuests(parts[1]);
			SendMessage(player, ex.ToString() + " quest file(s) written to EDZ_Quests/Quests. Edit them there; a file with the same ID overrides Quests.json on Reload config.");
			return;
		}
		if (cmd == "actionlog")
		{
			string auid = player.GetIdentity().GetId();
			if (m_ActionLog.Find(auid) >= 0)
			{
				m_ActionLog.RemoveItem(auid);
				SendMessage(player, "Registro de ações desativado.");
			}
			else
			{
				m_ActionLog.Insert(auid);
				SendMessage(player, "Registro de ações ativado: o nome da classe de cada ação aparecerá aqui. Use 'actionlog' novamente para parar.");
			}
			return;
		}
		if (cmd == "npc" || cmd == "walk")
		{
			// npc here <id> : move the NPC to where you stand (and write NPCs.json); walk <id|near> : send it walking to you
			string nid = "";
			if (cmd == "npc" && parts.Count() > 2 && EDZ_QUtil.Lower(parts[1]) == "here")
				nid = parts[2];
			else if (cmd == "walk" && parts.Count() > 1)
				nid = parts[1];
			if (nid == "")
			{
				SendMessage(player, "Usage: npc here <npc id>  |  walk <npc id|near>");
				return;
			}
			EDZ_QNPCDef def;
			if (nid == "near")
				def = NearestNPC(player.GetPosition());
			else
				def = FindNPC(nid);
			int ni = NpcIndex(def);
			if (!def || ni < 0 || ni >= m_NpcObjects.Count() || !m_NpcObjects[ni])
			{
				SendMessage(player, "No NPC '" + nid + "'.");
				return;
			}
			EDZ_QuestNPC body = EDZ_QuestNPC.Cast(m_NpcObjects[ni]);
			if (cmd == "walk")
			{
				if (!body)
				{
					SendMessage(player, def.Name + " is a board, it does not walk.");
					return;
				}
				if (StartLeg(ni, body, def, player.GetPosition(), GetGame().GetTickTime()))
					SendMessage(player, def.Name + " is walking to you.");
				else
					SendMessage(player, def.Name + " is already here.");
				return;
			}
			def.Position = player.GetPosition();
			vector po = player.GetOrientation();
			def.Orientation = Vector(po[0], 0, 0);
			if (body)
				body.EDZ_StopWalking();
			if (ni < m_NpcWalkState.Count())
				m_NpcWalkState[ni] = 0;
			m_NpcObjects[ni].SetPosition(def.Position);
			m_NpcObjects[ni].SetOrientation(def.Orientation);
			// a board or other static giver stands where its model rests on the ground, which is not where its origin
			// meets your feet: the height written to NPCs.json is the one it really has
			if (!body)
				def.Position = RestOnGround(m_NpcObjects[ni], def.Orientation);
			EDZ_QJson<EDZ_QNPCs>.SaveFile(EDZ_QConst.FILE_NPCS, m_NPCs, EDZ_QNotes.NPCs(), EDZ_QNotes.HEADER);
			// every client finds a static giver by where it stands, so all of them are told
			if (StaticGiverIndex(ni))
			{
				foreach (string movedUid, PlayerBase movedFor : m_Online)
				{
					if (movedFor && movedFor.GetIdentity())
						SendState(movedFor);
				}
			}
			SendMessage(player, def.Name + " moved to " + def.Position.ToString() + " and NPCs.json written.");
			return;
		}
		if (cmd == "emotes")
		{
			SendMessage(player, "Emotes: " + EDZ_QEmotes.Names());
			return;
		}
		if (cmd == "emote")
		{
			if (parts.Count() < 3)
			{
				SendMessage(player, "Usage: emote <npc id|near> <name> [hold seconds]");
				return;
			}
			EDZ_QNPCDef en;
			if (parts[1] == "near")
				en = NearestNPC(player.GetPosition());
			else
				en = FindNPC(parts[1]);
			if (!en)
			{
				SendMessage(player, "No NPC '" + parts[1] + "'.");
				return;
			}
			float hold = 0;
			if (parts.Count() > 3)
				hold = parts[3].ToFloat();
			NpcEmote(en, parts[2], hold);
			SendMessage(player, en.Name + ": " + parts[2]);
			return;
		}
		if (parts.Count() < 2)
		{
			SendMessage(player, "Usage: emote <npc|near> <name> | emotes | export <quest|all> | list | reload | reset <player> <quest|all> | give <player> <quest> | complete <player> <quest> | stats <player> | achieve <player> <id> | xp <player> <amount> | tier <player> <n> | npc here <id> | walk <npc|near> | actionlog");
			return;
		}
		PlayerBase target = FindPlayerLoose(parts[1]);
		if (!target)
		{
			SendMessage(player, "No online player matches '" + parts[1] + "'.");
			return;
		}
		EDZ_QPlayerData tpd = GetData(target);
		string questId = "";
		if (parts.Count() > 2)
			questId = parts[2];
		if (cmd == "xp" || cmd == "tier")
		{
			if (!m_Settings.EnableLevels)
			{
				SendMessage(player, "EnableLevels is off in Settings.json.");
				return;
			}
			int delta = questId.ToInt();
			if (cmd == "tier")
			{
				int wantTier = delta;
				if (wantTier < 0 || wantTier > m_Settings.Levels.Count())
				{
					SendMessage(player, "Tiers go from 0 to " + m_Settings.Levels.Count().ToString() + ".");
					return;
				}
				int wantXP = 0;
				if (wantTier > 0)
					wantXP = m_Settings.Levels[wantTier - 1].XP;
				delta = wantXP - tpd.GetStat(EDZ_QConst.STAT_XP);
			}
			AddExperience(target, tpd, delta, "an admin");
			SavePlayer(tpd);
			SendMenu(target, null, "");
			int nowXP = tpd.GetStat(EDZ_QConst.STAT_XP);
			SendMessage(player, tpd.Name + " now has " + nowXP.ToString() + " XP, " + LevelTitle(LevelOf(tpd)) + ".");
			return;
		}
		if (cmd == "stats")
		{
			string st = tpd.Name + ": ";
			foreach (EDZ_QStat s : tpd.Stats)
				st += s.Key + "=" + s.Value.ToString() + "  ";
			st += "| completed: ";
			foreach (EDZ_QCompleted c : tpd.Completed)
				st += c.QuestID + "x" + c.Count.ToString() + " ";
			st += "| achievements: ";
			foreach (string aid : tpd.Earned)
			{
				st += aid;
				EDZ_QAchievementDef earnedDef = FindAchievement(aid);
				if (earnedDef && earnedDef.Tiered())
					st += "#" + TierOf(tpd, earnedDef).ToString();   // the step of a tiered medal
				st += " ";
			}
			SendMessage(player, st);
			return;
		}
		if (cmd == "reset")
		{
			if (questId == "all")
			{
				foreach (EDZ_QActive ra0 : tpd.Active)
				{
					RemoveStashes(tpd.UID, ra0.QuestID, true);
					RemoveSpawns(tpd.UID, ra0.QuestID);
					EDZ_QQuestDef rq0 = FindQuest(ra0.QuestID);
					if (rq0)
						TakeStartItems(target, rq0);
				}
				tpd.Active.Clear();
				tpd.Completed.Clear();
				tpd.Earned.Clear();
				tpd.Stats.Clear();
				tpd.Pending.Clear();
				tpd.Met.Clear();
				tpd.Tracked = "";
			}
			else
			{
				EDZ_QActive ra = tpd.FindActive(questId);
				if (ra)
				{
					RemoveStashes(tpd.UID, questId, true);
					RemoveSpawns(tpd.UID, questId);
					EDZ_QQuestDef rq1 = FindQuest(questId);
					if (rq1)
						TakeStartItems(target, rq1);
					tpd.Active.RemoveItem(ra);
				}
				EDZ_QCompleted rc = tpd.FindCompleted(questId);
				if (rc)
					tpd.Completed.RemoveItem(rc);
				if (tpd.Tracked == questId)
					tpd.Tracked = "";
			}
			RecountObjectSets();
			SavePlayer(tpd);
			SendState(target);
			SendMessage(player, "Reset " + questId + " for " + tpd.Name + ".");
			return;
		}
		if (cmd == "give")
		{
			if (Accept(target, questId, null, true))
				SendMessage(player, "Gave " + questId + " to " + tpd.Name + ".");
			else
				SendMessage(player, tpd.Name + " cannot take " + questId + " right now (missing, active, locked or on cooldown).");
			return;
		}
		if (cmd == "complete")
		{
			EDZ_QQuestDef cq = FindQuest(questId);
			EDZ_QActive ca = tpd.FindActive(questId);
			if (!cq || !ca)
			{
				SendMessage(player, tpd.Name + " does not have " + questId + " active.");
				return;
			}
			foreach (EDZ_QObjectiveProgress cpr : ca.Objectives)
			{
				cpr.Done = true;
				cpr.Count = cq.Objectives[cpr.Index].Count;
			}
			Complete(target, tpd, cq, ca, null);
			SendMessage(player, "Completed " + questId + " for " + tpd.Name + ".");
			return;
		}
		if (cmd == "achieve")
		{
			EDZ_QAchievementDef adef;
			foreach (EDZ_QAchievementDef ac : m_Achievements.Entries)
			{
				if (ac.ID == questId)
					adef = ac;
			}
			if (!adef)
			{
				SendMessage(player, "No achievement '" + questId + "' in Achievements.json.");
				return;
			}
			if (adef.Tiered())
			{
				// a tiered medal: each call grants the next step
				int achNext = TierOf(tpd, adef) + 1;
				if (achNext > adef.TierCount())
				{
					SendMessage(player, tpd.Name + " already has every step of " + questId + ".");
					return;
				}
				GrantTier(target, tpd, adef, achNext);
				SavePlayer(tpd);
				SendState(target);
				SendMessage(player, "Granted " + questId + " step " + achNext.ToString() + " (" + adef.TierName(achNext) + ") to " + tpd.Name + " (rewards and XP included). Run it again for the next step.");
				return;
			}
			if (tpd.HasAchievement(questId))
			{
				SendMessage(player, tpd.Name + " already has " + questId + ".");
				return;
			}
			GrantAchievement(target, tpd, adef);
			SavePlayer(tpd);
			SendState(target);
			SendMessage(player, "Granted achievement " + questId + " to " + tpd.Name + " (rewards and XP included).");
			return;
		}
		SendMessage(player, "Unknown command '" + cmd + "'.");
	}

	void SelfTest()
	{
		EDZ_QMenuData d = new EDZ_QMenuData;
		d.NpcName = "SelfTest";
		d.IsAdmin = true;
		EDZ_QPlayerData fake = new EDZ_QPlayerData;
		foreach (EDZ_QQuestDef q : m_Quests.Quests)
			d.Quests.Insert(QuestInfo(fake, q, null));
		string json = EDZ_QJson<EDZ_QMenuData>.Save(d);
		EDZ_QMenuData back = new EDZ_QMenuData;
		bool ok = EDZ_QJson<EDZ_QMenuData>.Load(json, back);
		Print("[EDZ_Quests] selftest: json " + json.Length().ToString() + " chars, parse=" + ok.ToString() + ", npc='" + back.NpcName + "', quests=" + back.Quests.Count().ToString() + ", admin=" + back.IsAdmin.ToString());
	}
}

// ---------------- defaults written on first start ----------------

class EDZ_QDefaults
{
	static EDZ_QObjectiveDef Obj(string type, string text, int count)
	{
		EDZ_QObjectiveDef o = new EDZ_QObjectiveDef;
		o.Type = type;
		o.Text = text;
		o.Count = count;
		return o;
	}

	static void FillNPCs(EDZ_QNPCs n)
	{
		EDZ_QNPCDef q = new EDZ_QNPCDef;
		q.ID = "quartermaster";
		q.Name = "Quartermaster Hale";
		q.ClassName = "EDZ_QuestNPC";
		q.Position = "10050 0 11050";
		q.Orientation = "90 0 0";
		q.Clothing.Insert("MilitaryBeret_UN");
		q.Clothing.Insert("M65Jacket_Olive");
		q.Clothing.Insert("CargoPants_Green");
		q.Clothing.Insert("MilitaryBoots_Black");
		q.Clothing.Insert("PlateCarrierVest");
		q.InHands = "Paper";
		q.Greeting = "EXAMPLE NPC - move me in NPCs.json. Need work? I have plenty.";
		q.IdleEmotes.Insert("watching");
		q.IdleEmotes.Insert("timeout");
		q.IdleEmotes.Insert("shrug");
		q.GreetEmote = "greeting";
		n.NPCs.Insert(q);

		EDZ_QNPCDef h = new EDZ_QNPCDef;
		h.ID = "hunter";
		h.Name = "Old Tom";
		h.ClassName = "EDZ_QuestNPC_Rolf";
		h.Position = "10120 0 11090";
		h.Orientation = "200 0 0";
		h.Clothing.Insert("Ushanka_Green");
		h.Clothing.Insert("HuntingJacket_Autumn");
		h.Clothing.Insert("HunterPants_Autumn");
		h.Clothing.Insert("Wellies_Brown");
		h.InHands = "Mosin9130";
		h.Greeting = "EXAMPLE NPC - the woods are full of things that want you dead. Thin them out.";
		h.IdleEmotes.Insert("lookatme");
		h.IdleEmotes.Insert("think");
		h.IdleEmotes.Insert("nod");
		h.IdleEverySeconds = 45;
		h.GreetEmote = "nod";
		n.NPCs.Insert(h);
	}

	static void FillQuests(EDZ_QQuests qs)
	{
		// 1. auto-accepted welcome: go and talk to the quartermaster
		EDZ_QQuestDef w = new EDZ_QQuestDef;
		w.ID = "welcome";
		w.Name = "Report In";
		w.Category = "Main";
		w.Description = "EXAMPLE QUEST - every new arrival gets this automatically. Find Quartermaster Hale and report in.";
		w.GiverNPC = "";
		w.TurnInNPC = "quartermaster";
		w.AutoAccept = true;
		w.AbandonAllowed = false;
		w.FollowUp = "first_steps";
		EDZ_QObjectiveDef w1 = Obj("talk", "Talk to Quartermaster Hale", 1);
		w1.NPC = "quartermaster";
		w.Objectives.Insert(w1);
		w.Rewards.Insert(EDZ_QItem.Make("BandageDressing", 2));
		w.CompleteText = "Good, you can follow a map. Here is a bandage, you will need it.";
		qs.Quests.Insert(w);

		// 2. a chained starter: collect, then kill, then come back
		EDZ_QQuestDef f = new EDZ_QQuestDef;
		f.ID = "first_steps";
		f.Name = "First Steps";
		f.Category = "Main";
		f.Description = "EXAMPLE QUEST - a chain of objectives done in order: gather rags, put down a few infected, report back. The pay is fixed; on top of it the player picks one of three items (RewardChoices).";
		f.GiverNPC = "quartermaster";
		f.Prerequisites.Insert("welcome");
		f.FollowUp = "road_trip";
		EDZ_QObjectiveDef f1 = Obj("collect", "Collect 4 rags", 4);
		f1.Classes.Insert("Rag");
		f1.Consume = false;
		f.Objectives.Insert(f1);
		EDZ_QObjectiveDef f2 = Obj("kill", "Kill 5 infected", 5);
		f2.Classes.Insert("infected");
		f.Objectives.Insert(f2);
		EDZ_QObjectiveDef f3 = Obj("action", "Bandage yourself once", 1);
		f3.Classes.Insert("ActionBandageSelf");
		f.Objectives.Insert(f3);
		f.Rewards.Insert(EDZ_QItem.Make("Money_Dollar100", 5));
		f.RewardChoices.Insert(EDZ_QItem.Make("TunaCan", 2));
		f.RewardChoices.Insert(EDZ_QItem.Make("BandageDressing", 2));
		f.RewardChoices.Insert(EDZ_QItem.Make("Ammo_9x19", 15));
		f.RewardPicks = 1;
		f.AcceptText = "Rags, five of the dead, and prove you can patch yourself up. Then we talk.";
		f.AcceptEmote = "thumb";
		f.CompleteEmote = "clap";
		f.ProgressText = "Not done yet. The dead are not going to kill themselves.";
		f.CompleteText = "Not bad. Hale pays, Hale remembers.";
		qs.Quests.Insert(f);

		// 3. travel + deliver, with a time limit
		EDZ_QQuestDef r = new EDZ_QQuestDef;
		r.ID = "road_trip";
		r.Name = "Road Trip";
		r.Category = "Main";
		r.Description = "EXAMPLE QUEST - travel to a marked spot, bring something back within the time limit. Replace the position.";
		r.GiverNPC = "quartermaster";
		r.Prerequisites.Insert("first_steps");
		r.TimeLimitSeconds = 3600;
		EDZ_QObjectiveDef r1 = Obj("travel", "Reach the old checkpoint", 1);
		r1.Position = "10400 0 11300";
		r1.Radius = 25;
		r.Objectives.Insert(r1);
		EDZ_QObjectiveDef r2 = Obj("deliver", "Bring back 2 cans of food", 2);
		r2.Classes.Insert("Edible_Base");
		r.Objectives.Insert(r2);
		r.Rewards.Insert(EDZ_QItem.Make("Money_Dollar100", 10));
		r.AcceptText = "One hour. Checkpoint, then food, then here.";
		r.ProgressText = "Clock is ticking.";
		r.CompleteText = "Fast. I like fast.";
		qs.Quests.Insert(r);

		// 4. daily hunting contract from the second NPC
		EDZ_QQuestDef h = new EDZ_QQuestDef;
		h.ID = "wolf_cull";
		h.Name = "Wolf Cull";
		h.Category = "Daily";
		h.Description = "EXAMPLE DAILY - three wolves, pelts to prove it. Resets every day.";
		h.GiverNPC = "hunter";
		h.Repeat = "daily";
		EDZ_QObjectiveDef h1 = Obj("kill", "Kill 3 wolves", 3);
		h1.Classes.Insert("Animal_CanisLupus");
		h.Objectives.Insert(h1);
		EDZ_QObjectiveDef h2 = Obj("deliver", "Hand in 2 wolf pelts", 2);
		h2.Classes.Insert("WolfPelt");
		h.Objectives.Insert(h2);
		h.Sequential = false;
		h.Rewards.Insert(EDZ_QItem.Make("Ammo_308Win", 20));
		h.AcceptText = "Three wolves. Bring me two pelts and I will know you did it.";
		h.AcceptEmote = "point";
		h.CompleteEmote = "salute";
		h.ProgressText = "I can still hear them howling.";
		h.CompleteText = "Fine pelts. Same again tomorrow.";
		qs.Quests.Insert(h);

		// 5. progression quest with no NPC: survive a distance, completes by itself
		EDZ_QQuestDef m = new EDZ_QQuestDef;
		m.ID = "long_walk";
		m.Name = "The Long Walk";
		m.Category = "Challenge";
		m.Description = "EXAMPLE PROGRESSION QUEST - no NPC involved. Cover five kilometres on foot or wheels and it completes on its own.";
		m.AutoAccept = true;
		m.AutoComplete = true;
		m.AbandonAllowed = false;
		EDZ_QObjectiveDef m1 = Obj("stat", "Travel 5 km", 5000);
		m1.Stat = "distance_m";
		m.Objectives.Insert(m1);
		m.Rewards.Insert(EDZ_QItem.Make("Canteen", 1));
		qs.Quests.Insert(m);
	}

	static void FillAchievements(EDZ_QAchievements a)
	{
		a.Entries.Insert(Ach("first_blood", "First Blood", "Kill your first infected.", "Combat", "kills_infected", 1));
		a.Entries.Insert(Ach("hundred_club", "Hundred Club", "Kill one hundred infected.", "Combat", "kills_infected", 100));
		a.Entries.Insert(Ach("big_game", "Big Game", "Kill twenty five animals.", "Hunting", "kills_animal", 25));
		a.Entries.Insert(Ach("marathon", "Marathon", "Travel forty two kilometres.", "Exploration", "distance_m", 42000));
		a.Entries.Insert(Ach("survivor_day", "A Full Day", "Survive twenty four hours of play time.", "Survival", "playtime_s", 86400));
		a.Entries.Insert(Ach("handy", "Handy", "Craft ten things.", "Survival", "crafts", 10));
		a.Entries.Insert(Ach("angler", "Angler", "Reel in five fish.", "Survival", "fish_caught", 5));
		a.Entries.Insert(Ach("errand_runner", "Errand Runner", "Complete ten quests.", "Quests", "quests_completed", 10));
		a.Entries.Insert(Ach("petrolhead", "Petrolhead", "Drive five different vehicles.", "Exploration", "vehicles_driven", 5));
		EDZ_QAchievementDef nine = Ach("nine_lives", "Nine Lives", "Die nine times. It happens.", "Survival", "deaths", 9);
		nine.Hidden = true;
		a.Entries.Insert(nine);
		// a filtered kill medal: only wolves count (Classes), with any weapon
		EDZ_QAchievementDef wolf = Ach("wolf_pack", "Wolf Pack", "Kill ten wolves.", "Hunting", "kills_animal", 10);
		wolf.Classes.Insert("Animal_CanisLupus");
		a.Entries.Insert(wolf);
		// a tiered medal: one medal, earned again at each step, in bronze, silver, gold, platinum and diamond
		EDZ_QAchievementDef cull = Ach("the_cull", "The Cull", "Thin out the infected. Five steps, each one harder.", "Combat", "kills_infected", 25);
		cull.Rewards.Clear();
		cull.Tiers.Insert(Tier(25, 1));
		cull.Tiers.Insert(Tier(100, 2));
		cull.Tiers.Insert(Tier(500, 4));
		cull.Tiers.Insert(Tier(2000, 8));
		cull.Tiers.Insert(Tier(10000, 20));
		a.Entries.Insert(cull);
	}

	static EDZ_QAchievementTier Tier(int threshold, int notes)
	{
		EDZ_QAchievementTier t = new EDZ_QAchievementTier;
		t.Threshold = threshold;
		t.Rewards.Insert(EDZ_QItem.Make("Money_Dollar100", notes));
		return t;
	}

	static EDZ_QAchievementDef Ach(string id, string name, string desc, string cat, string stat, int threshold)
	{
		EDZ_QAchievementDef d = new EDZ_QAchievementDef;
		d.ID = id;
		d.Name = name;
		d.Description = desc;
		d.Category = cat;
		d.Stat = stat;
		d.Threshold = threshold;
		d.Rewards.Insert(EDZ_QItem.Make("Money_Dollar100", 2));
		return d;
	}
}
