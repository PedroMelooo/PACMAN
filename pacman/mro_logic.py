class MRO_Logic:
    def __init__(self):
        # Tabela Ping-Pong Ratio -> TTT (s) [Baseado no Artigo]
        self.ttt_table = [
            (0.00, 0.2667, 0.080), (0.2667, 0.3333, 0.100), (0.3333, 0.4000, 0.128),
            (0.4000, 0.4667, 0.160), (0.4667, 0.5333, 0.256), (0.5333, 0.6000, 0.320),
            (0.6000, 0.6667, 0.480), (0.6667, 0.7333, 0.512), (0.7333, 0.8000, 0.640),
            (0.8000, 0.8667, 1.024), (0.8667, 0.9333, 1.280), (0.9333, 2.0000, 2.560)
        ]
        # Tabela RLF Ratio -> Hysteresis (dB) [Baseado no Artigo]
        self.hyst_table = [
            (0.00, 0.15, 1.0), (0.15, 0.20, 1.5), (0.20, 0.25, 2.0),
            (0.25, 0.30, 2.5), (0.30, 0.35, 3.0), (0.35, 0.40, 3.5),
            (0.40, 0.45, 4.0), (0.45, 0.50, 4.5), (0.50, 0.55, 5.0),
            (0.55, 0.60, 5.5), (0.60, 0.65, 6.0), (0.65, 0.70, 6.5),
            (0.70, 0.75, 7.0), (0.75, 0.80, 7.5), (0.80, 0.85, 8.0),
            (0.85, 0.90, 8.5), (0.90, 0.95, 9.0), (0.95, 2.00, 9.5)
        ]

    def get_intent(self, cell_id, pp_ratio, rlf_ratio):
        """
        Retorna uma LISTA de intenções (pode querer mudar TTT e Hyst ao mesmo tempo).
        """
        intents = []
        
        # 1. Decisão de TTT
        target_ttt = 0.064 # Default
        for (min_p, max_p, val) in self.ttt_table:
            if min_p <= pp_ratio < max_p:
                target_ttt = val
                break
        
        # Se o valor alvo for diferente do padrão (ou atual), gera intenção
        # Simplificação: Sempre manda a intenção se houver instabilidade
        if pp_ratio > 0.0:
            intents.append({
                "xapp": "MRO", "cell": cell_id, 
                "param": "TTT", "value": target_ttt,
                "reason": f"High Ping-Pong ({pp_ratio:.2f})"
            })

        # 2. Decisão de Hysteresis
        target_hyst = 0.0
        for (min_r, max_r, val) in self.hyst_table:
            if min_r <= rlf_ratio < max_r:
                target_hyst = val
                break
        
        if rlf_ratio > 0.0:
            intents.append({
                "xapp": "MRO", "cell": cell_id, 
                "param": "Hysteresis", "value": target_hyst,
                "reason": f"High RLF ({rlf_ratio:.2f})"
            })
            
        return intents
