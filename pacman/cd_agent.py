class CD_Agent:
    def __init__(self, sdl_ref):
        self.sdl = sdl_ref

    def check_conflicts(self, proposed_intents, current_kpis):
        """
        Analisa conflitos Diretos, Indiretos e Implícitos.
        """
        conflicts = []
        current_time = 0 # Placeholder
        
        # 1. ImCD (Implicit): Verifica degradação da rede
        if self.sdl.detect_kpi_degradation(current_kpis):
            conflicts.append("IMPLICIT_DEGRADATION")

        # Se só tem 1 intenção, não tem conflito entre xApps (mas pode ter com o histórico)
        if len(proposed_intents) < 2:
            return conflicts

        # 2. DCD (Direct): Dois xApps mexendo na MESMA Célula e MESMO Parâmetro?
        # (Neste caso simplificado, focamos no alvo comum)
        targets = [i['cell'] for i in proposed_intents]
        
        # Se houver duplicata nos alvos (ex: MRO e MLB atuando na Célula 1)
        if len(set(targets)) < len(targets):
            # 3. ICD (Indirect): Parâmetros diferentes, mas mesmo grupo?
            params = [i['param'] for i in proposed_intents]
            
            # Verifica se os parâmetros são do grupo de Handover
            handover_params = self.sdl.param_groups["HANDOVER_CONTROL"]
            
            collision_count = 0
            for p in params:
                if p in handover_params:
                    collision_count += 1
            
            if collision_count >= 2:
                conflicts.append(f"INDIRECT_HANDOVER_CONFLICT (Target overlap)")

        return conflicts
