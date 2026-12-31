import React, { useEffect, useState } from "react";
import { game_status_t, leaderboard_entry_t, me_response_t } from "./types";
import { useGameStatus} from "./GameStatus";

const TOP_PLAYERS = 10;

const status_text = (status?: game_status_t) => {
    switch (status) {
        case game_status_t.ENDED:
            return "Final Results";
        case game_status_t.LIVE:
            return "Live"
        case game_status_t.WAITING:
            return "Game hasn't started yet";
        default:
            return "Connecting to Server";
    }
};

const BigBoard = () => {
    const status = useGameStatus();
    const [isAdmin, setIsAdmin] = useState<boolean>();
    const [players, setPlayers] = useState<leaderboard_entry_t[]>([]);

    useEffect(() => {
        const fetch_me = () => {
            fetch("/api/me")
            .then((response) => {
                if (!response.ok) throw Error(response.statusText);
                return response.json() as Promise<me_response_t>;
            })
            .then((data) => setIsAdmin(data.is_admin))
            .catch((error) => {
                console.error(error);
                setTimeout(fetch_me, 2000);
            });
        };
        fetch_me();
    }, []);

    useEffect(() => {
        if (!isAdmin) {
            return;
        }

        const fetch_players = () => {
            fetch("/api/leaderboard")
            .then((response) => {
                if (!response.ok) throw Error(response.statusText);
                return response.json() as Promise<leaderboard_entry_t[]>;
            })
            .then((data) => setPlayers(data.slice(0, TOP_PLAYERS)))
            .catch((error) => console.error(error));
        };

        fetch_players();
        const interval_id = setInterval(fetch_players, 5000);
        return () => clearInterval(interval_id);
    }, [isAdmin]);

    if (isAdmin === undefined) return <div>Loading...</div>;
    if(!isAdmin) return <div>You don't have access to this page, get off.</div>;

    return (
        <div className="board">
            <h1 className="board-header">Omakase Leaderboard</h1>
            <span className={`board-status status-${status}`}>{status_text(status)}</span>
            <div className="board-players">
                {players.map((player) => (
                    <div className={`board-row rank-${player.rank}`} key={player.id}>
                        <span className = "board-rank">{player.rank}</span>
                        <span className = "board-name">{player.username}</span>
                        <span>${player.value.toLocaleString()}</span>
                    </div>
                ))}
            </div>
        </div>
    );
};

export default BigBoard