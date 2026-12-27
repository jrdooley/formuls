S = library("src.lib"); H = library("shifters.lib");
process = S.src : H.psyncLlin(S.srcf0, 1024, 4, S.semis);
