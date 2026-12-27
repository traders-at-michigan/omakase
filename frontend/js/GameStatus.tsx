import React, { createContext, useEffect, useState } from "react";
import { game_status_t, status_response_t } from "./types";

export const GameStatusContext = createContext<game_status_t | undefined>(undefined);

// we ask the server for the status every 2 seconds
export const useGameStatus = () => {
    const [status, setStatus] = useState<game_status_t>();

    useEffect(() => {
        const fetch_status = () => {
            fetch("/api/status")
            .then((response) => {
                if (!response.ok) {
                    throw Error(response.statusText);
                }
                return response.json() as Promise<status_response_t>;
            })
            .then((data) => setStatus(data.status))
            .catch((error) => {
                console.error(error);
                setStatus(undefined);
            });
        };
        fetch_status();
        const interval_id = setInterval(fetch_status, 2000);
        return () => clearInterval(interval_id);
    }, []);

    return status;
};

export const StatusBanner = ({ status }: {status?: game_status_t }) => {
    if (status === game_status_t.LIVE) {
        return null;
    }
    let text = "Connecting to server...";
    if (status === game_status_t.WAITING) {
        text = "Game hasn't started";
    }
    if(status === game_status_t.ENDED) {
        text = "Game over";
    }
    return <div className="status-banner">{text}</div>;
}