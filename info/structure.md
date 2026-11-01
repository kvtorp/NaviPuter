```mermaid
flowchart TD
    subgraph base
        basic_types.h
        vector.h
        persistence.h
        angles.h

        subgraph sources-base
            checksum.cpp
            angles.cpp
        end
    end

    subgraph ui-base
        screen.h
    end


    subgraph calculation
        positions.h
        
        subgraph sources-calc
            positions.cpp
        end
    end

    subgraph presentation
        stars.h
        menus.h
        wizards.h
        calculations.h
        
        subgraph sources-pres
            menus.cpp
            stars.cpp
            wizards.cpp
            calculations.cpp
            
        end
        
    end

    base ~~~ calculation
    ui-base ~~~ presentation
    base ~~~ presentation

    basic_types.h --> screen.h
    basic_types.h --> stars.h
    basic_types.h --> positions.h

    vector.h --> stars.h

    persistence.h --> stars.h
    persistence.h --> checksum.cpp

    screen.h --> menus.h
    screen.h --> wizards.h
    screen.h --> calculations.h
    screen.h --> stars.h


    stars.h --> menus.cpp
    stars.h --> wizards.cpp
    stars.h --> stars.cpp
    
    angles.h --> stars.cpp
    angles.h --> calculations.cpp
    angles.h --> angles.cpp

    menus.h --> menus.cpp

    wizards.h --> menus.cpp
    wizards.h --> wizards.cpp

    calculations.h --> menus.cpp
    calculations.h --> wizards.cpp
    calculations.h --> calculations.cpp

    positions.h --> wizards.cpp
    positions.h --> calculations.cpp
    positions.h --> positions.cpp






  






```