/*
H3_FRONT_SCENE_RULES.H

(Halo 3 mode) When Chupathingy's own Halo 3 front end (h3_front_scene.inc)
lets its background level's camera move, without the engine's state, so a
test can run the rules (tools/test_h3_front_scene_rules.py).

Each new view of the background level - the first frame once it is up, a
still's camera set on its shot, the next shot - draws objects whose shaders
the renderer may not have made yet. On a slow GPU, or a software renderer,
that frame can take many seconds: 48 to 50 s on the test rig's llvmpipe.
A frame like that in the middle of a matchmaking join loses the join: the
server waits 45 s for its players, then ends the match. So while a search
is on, or a game is being joined, the camera is held where it is (no still
taken, no next shot), and an invite's join waits until the level's first
frames are drawn.
*/

#ifndef H3_FRONT_SCENE_RULES_H
#define H3_FRONT_SCENE_RULES_H

/* (the frames the background level is drawn, once up, before it counts as
settled: the first one makes the shaders of its first view) */
#define H3FS_SETTLED_FRAMES 3

/* whether the camera is held still this frame: a matchmaking search on (or
its game found), or a game's join under way (an invite waiting, a client
searching for or joined to its host) */
static inline int h3fs_rules_camera_held(int match_busy, int join_under_way)
{
	return match_busy || join_under_way;
}

/* whether the front end's level has settled for a join to begin: not this
front end's level (nothing to wait for), or drawn its first frames */
static inline int h3fs_rules_scene_settled(int scene_ours_up, long frames_up)
{
	return !scene_ours_up || frames_up >= H3FS_SETTLED_FRAMES;
}

/* (a held frame) the shot's start moved on by the frame's length, so the
shot goes on from where it was once the camera is let go */
static inline unsigned long h3fs_rules_shot_at_held(unsigned long shot_at, unsigned long last_frame, unsigned long now)
{
	return last_frame && now > last_frame ? shot_at + (now - last_frame) : shot_at;
}

#endif
